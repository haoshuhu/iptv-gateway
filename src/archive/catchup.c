#include "gw.h"
#include "archive/auth.h"
#include "archive/catchup.h"
#include "epg/parser.h"

/* One bounded table.  The values are short-lived operator URLs, never written
 * to disk and never copied into a response. */
typedef struct {
  char no[16];
  char url[1024];
} Archive;
static Archive *archive;
static int archive_n;
static unsigned long archive_version;
static int archive_fail;
static int archive_ran;
static pthread_mutex_t archive_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_t archive_thread;
static int archive_thread_started;
static volatile sig_atomic_t archive_stop_flag;

static void strip_window(const char *src, char *dst, size_t cap) {
  const char *q = strchr(src, '?');
  if (!q) {
    fmt(dst, cap, "%s", src);
    return;
  }
  size_t o = (size_t)(q - src) + 1;
  if (o >= cap)
    o = cap - 1;
  memcpy(dst, src, o);
  dst[o] = 0;
  const char *p = q + 1;
  while (*p) {
    const char *amp = strchr(p, '&');
    size_t l = amp ? (size_t)(amp - p) : strlen(p);
    int drop = (l >= 16 && !strncmp(p, "utcprogrambegin=", 16)) ||
               (l >= 14 && !strncmp(p, "utcprogramend=", 14));
    if (!drop && l && o + l + 2 < cap) {
      if (o > (size_t)(q - src) + 1)
        dst[o++] = '&';
      memcpy(dst + o, p, l);
      o += l;
      dst[o] = 0;
    }
    if (!amp)
      break;
    p = amp + 1;
  }
}

/* Availability is sampled in yesterday's late evening, where a catch-up
 * service normally has complete recordings.  It tells whether the account
 * has a catch-up stream for the channel; per-request time availability still
 * belongs to the operator and is checked when a player asks for a time. */
bool archive_probe_window(time_t now, char *start, size_t s, char *end, size_t e) {
  // Tianjin uses UTC+8. Subtract a day before conversion to normalize month ends.
  time_t yesterday = now - 16 * 3600;
  struct tm tm;
  if (!gmtime_r(&yesterday, &tm))
    return false;
  return strftime(start, s, "%Y-%m-%d+20:00:00", &tm) &&
         strftime(end, e, "%Y-%m-%d+23:00:00", &tm);
}

static void escaped(const char *s, char *out, size_t cap) {
  size_t o = 0;
  for (; *s && o + 4 < cap; s++)
    if (*s == ':') {
      out[o++] = '%';
      out[o++] = '3';
      out[o++] = 'A';
    } else
      out[o++] = *s;
  out[o] = 0;
}

static bool valid_replay(const char *url) {
  if (strncmp(url, "rtsp://", 7) || strpbrk(url, " \r\n\t"))
    return false;
  const char *host = url + 7;
  const char *media = strchr(host, '/');
  if (!media || media == host || memchr(host, '?', (size_t)(media - host)))
    return false;
  return true;
}

// Station alternates can be SD, HD or UHD versions of the same programme.
// Only the primary station may supply a replay, for both scans and viewers.
static int resolve_replay(const Channel *ch, const char *qstart,
                          const char *qend, char *out, size_t cap) {
  char path[768], tmp[1024];
  size_t len = 0;
  char *body = malloc(65536);
  if (!body)
    return -1;
  if (fmt(path, sizeof path,
          "/iptvepg/frame1030/TVOD_URLS.jsp?channelNum=%s&startTime=%s&endTime=%s",
          ch->no, qstart, qend) < 0) {
    free(body);
    return -1;
  }
  int status = auth_platform_get(path, body, 65536, &len);
  int rc = -1;
  if (status == -2 || status == -3)
    rc = -2;
  else if (status == 200 && len < 65536) {
    const char *data = trim(body);
    const char *end = body + len, *v = json_value(data, end, "playUrl");
    const char *after = v ? json_decode(v, end, tmp, sizeof tmp) : NULL;
    rc = -3;
    if (!*data || !strcmp(data, "[]") || !strcmp(data, "{}"))
      rc = 0;
    else if (after && (size_t)(after - v - 2) < sizeof tmp &&
             valid_replay(tmp)) {
      strip_window(tmp, out, cap);
      rc = *out ? 1 : -3;
    }
  }
  memset(body, 0, 65536);
  free(body);
  return rc;
}

static bool find_url(const Channel *ch, unsigned long version, char *out,
                     size_t cap) {
  bool found = false;
  pthread_mutex_lock(&archive_mu);
  for (int i = 0; archive_version == version && i < archive_n; i++)
    if (!strcmp(archive[i].no, ch->no)) {
      found = fmt(out, cap, "%s", archive[i].url) >= 0;
      break;
    }
  pthread_mutex_unlock(&archive_mu);
  return found;
}

static int collect(unsigned long version) {
  Catalog *c = catalog_acquire();
  if (!c || c->n == 0) {
    catalog_release(c);
    return 1;
  }
  Archive *next = calloc((size_t)c->n, sizeof *next);
  if (!next) {
    catalog_release(c);
    return -1;
  }
  char start[40], end[40], qs[128], qe[128];
  time_t sample = auth_replay_sample(version);
  if (!sample || !archive_probe_window(sample, start, sizeof start, end, sizeof end)) {
    free(next);
    catalog_release(c);
    return -2;
  }
  escaped(start, qs, sizeof qs);
  escaped(end, qe, sizeof qe);
  int n = 0, invalid = 0, failed = 0;
  for (int i = 0; i < c->n && !archive_stop_flag; i++) {
    const Channel *ch = &c->row[i];
    if (ch->archive)
      continue; /* the external subscription already supplies this row */
    char url[1024];
    int rc = resolve_replay(ch, qs, qe, url, sizeof url);
    // Retry only the failed station. Do not carry a URL across logins.
     if ((rc == -1 || rc == -3) && auth_session_version() == version &&
         !archive_stop_flag && !stopping) {
       usleep(150000);
       rc = resolve_replay(ch, qs, qe, url, sizeof url);
     }
     if (rc == -2 || auth_session_version() != version) {
      invalid = 1;
      break;
    }
    if (rc < 0) {
       if (++failed >= 3)
         break;
       if (find_url(ch, version, url, sizeof url))
         rc = 1;
     } else {
       failed = 0;
     }
     if (rc == 1) {
      fmt(next[n].no, sizeof next[n].no, "%s", ch->no);
      fmt(next[n].url, sizeof next[n].url, "%s", url);
      n++;
    }
    usleep(40000);
  }
  catalog_release(c);
  if (invalid || auth_session_version() != version) {
    free(next);
    return -2;
  }
  if (failed >= 3 || archive_stop_flag || stopping) {
    free(next);
    return -1;
  }
  pthread_mutex_lock(&archive_mu);
  Archive *old = archive;
  archive = next;
  archive_n = n;
  archive_version = version;
  archive_ran = 1;
  archive_fail = 0;
  pthread_mutex_unlock(&archive_mu);
  free(old);
  return 0;
}

static void *archive_worker(void *arg) {
  (void)arg;
  bool retried = false;
  while (!archive_stop_flag && !stopping) {
#ifdef GW_TEST_AUTH
    if (auth_test_bypass()) {
      for (int i = 0; i < 60 && !archive_stop_flag && !stopping; i++)
        usleep(100000);
      continue;
    }
#endif
    unsigned long version = auth_session_version();
    if (!version) {
      for (int i = 0; i < 10 && !archive_stop_flag && !stopping; i++)
        usleep(100000);
      continue;
    }
    int rc = collect(version);
    if (rc > 0) {
      for (int i = 0; i < 20 && !archive_stop_flag && !stopping; i++)
        usleep(100000);
      continue;
    }
    if (rc < 0) {
      pthread_mutex_lock(&archive_mu);
      archive_fail = rc == -2 ? 2 : 1;
      pthread_mutex_unlock(&archive_mu);
      int seconds = rc == -2 ? cfg.operator_retry : cfg.net_retry;
      // Retry an interrupted scan once on a fresh login. Repeated rejection
      // must still respect the configured backoff.
      bool retry = false;
      for (int i = 0; i < seconds && !archive_stop_flag && !stopping; i++) {
        unsigned long current = auth_session_version();
        if (rc == -2 && !retried && current && current != version) {
          retry = true;
          break;
        }
        sleep(1);
      }
      retried = retry;
    } else {
      retried = false;
      for (int i = 0; i < cfg.refresh && !archive_stop_flag && !stopping; i++) {
        if (auth_session_version() != version)
          break;
        usleep(1000000);
      }
    }
  }
  return NULL;
}

void archive_start(void) {
  archive_stop_flag = 0;
  pthread_attr_t attr;
  pthread_attr_init(&attr);
  pthread_attr_setstacksize(&attr, 512 * 1024);
  if (pthread_create(&archive_thread, &attr, archive_worker, NULL) == 0)
    archive_thread_started = 1;
  pthread_attr_destroy(&attr);
}

void archive_stop(void) {
  archive_stop_flag = 1;
  if (archive_thread_started) {
    pthread_join(archive_thread, NULL);
    archive_thread_started = 0;
  }
}

bool archive_available(const Channel *ch) {
  if (!ch || !auth_ready())
    return false;
  int found = 0;
  pthread_mutex_lock(&archive_mu);
  for (int i = 0; i < archive_n; i++)
    if (!strcmp(archive[i].no, ch->no)) {
      found = 1;
      break;
    }
  pthread_mutex_unlock(&archive_mu);
  return found;
}

// collect() walks the catalogue in order. A single pass gives a consistent
// snapshot for a playlist or health check, with no lock held during output.
int archive_flags(const Catalog *list, bool flags[MAX_ROWS]) {
  if (!list)
    return 0;
  bool ready = auth_ready();
  int count = 0, cursor = 0;
  pthread_mutex_lock(&archive_mu);
  for (int i = 0; i < list->n; i++) {
    bool hit = ready && cursor < archive_n &&
               !strcmp(archive[cursor].no, list->row[i].no);
    cursor += hit;
    flags[i] = hit || list->row[i].archive;
    count += flags[i];
  }
  // A replacement catalogue may have removed or reordered stations.
  if (ready && cursor != archive_n) {
    for (int i = 0; i < list->n; i++) {
      if (flags[i])
        continue;
      for (int j = cursor; j < archive_n; j++)
        if (!strcmp(archive[j].no, list->row[i].no)) {
          flags[i] = true;
          count++;
          break;
        }
    }
  }
  pthread_mutex_unlock(&archive_mu);
  return count;
}

static int local_stamp(time_t t, char *out, size_t cap) {
  struct tm tm;
  return localtime_r(&t, &tm) && strftime(out, cap, "%Y%m%d%H%M%S", &tm) == 14
             ? 0
             : -1;
}
static time_t parse_stamp(const char *s) {
  if (strlen(s) != 14 || strspn(s, "0123456789") != 14)
    return -1;
  struct tm t = {.tm_isdst = -1};
  if (sscanf(s, "%4d%2d%2d%2d%2d%2d", &t.tm_year, &t.tm_mon, &t.tm_mday,
             &t.tm_hour, &t.tm_min, &t.tm_sec) != 6)
    return -1;
  t.tm_year -= 1900;
  t.tm_mon--;
  time_t v = mktime(&t);
  char check[16];
  return v < 0 || local_stamp(v, check, sizeof check) || strcmp(check, s) ? -1
                                                                         : v;
}
static int utc_plus(const time_t t, char *out, size_t cap) {
  struct tm tm;
  return gmtime_r(&t, &tm) && strftime(out, cap, "%Y%m%d%H%M%S", &tm) == 14
             ? 0
             : -1;
}
static int fresh_base(const Channel *ch, time_t begin, time_t finish,
                      char *out, size_t cap) {
  struct tm a, b;
  char start[40], end[40], qs[128], qe[128];
  localtime_r(&begin, &a);
  localtime_r(&finish, &b);
  strftime(start, sizeof start, "%Y-%m-%d+%H:%M:%S", &a);
  strftime(end, sizeof end, "%Y-%m-%d+%H:%M:%S", &b);
  escaped(start, qs, sizeof qs);
  escaped(end, qe, sizeof qe);
  return resolve_replay(ch, qs, qe, out, cap);
}

int archive_stream_url(const Channel *ch, const char *q, char *url, size_t len,
                       time_t now) {
  unsigned long version = auth_session_version();
  if (!version)
    return 503;
  char base[1024];
  char b[32] = {0}, e[32] = {0}, d[32] = {0};
  int has = query(q, "b", b, sizeof b);
  if (!has && ch->live)
    return 404;
  time_t begin = has ? parse_stamp(b) : now - cfg.fallback_offset;
  if (begin < 0 || local_stamp(begin, b, sizeof b))
    return 400;
  long duration = cfg.default_duration;
  if (query(q, "d", d, sizeof d)) {
    if (!*d || strspn(d, "0123456789") != strlen(d))
      return 400;
    duration = strtol(d, NULL, 10);
  }
  if (duration < cfg.min_duration)
    duration = cfg.min_duration;
  if (duration > cfg.max_duration)
    duration = cfg.max_duration;
  time_t finish = query(q, "e", e, sizeof e) ? parse_stamp(e) : begin + duration;
  if (finish <= begin || finish - begin > cfg.max_duration ||
      local_stamp(finish, e, sizeof e))
    return 400;
  // Reuse a scanned base only for an empty response in the same session.
  int fresh = fresh_base(ch, begin, finish, base, sizeof base);
  bool cached = fresh == 0 && find_url(ch, version, base, sizeof base);
  bool usable = (fresh == 1 || cached) && auth_session_version() == version;
  if (cfg.log_level >= 3) {
    char event[128];
    fmt(event, sizeof event, "replay ch=%s begin=%s end=%s fresh=%d source=%s",
        ch->no, b, e, fresh, !usable ? "none" : cached ? "archive" : "primary");
    note(event);
  }
  if (!usable)
    return 503;
  char ub[32], ue[32];
  if (utc_plus(begin, ub, sizeof ub) || utc_plus(finish, ue, sizeof ue))
    return 400;
  char sep = strchr(base, '?') ? '&' : '?';
  if (fmt(url, len, "%s%cutcprogrambegin=%s+00&utcprogramend=%s+00", base, sep,
          ub, ue) < 0)
    return 503;
  return 200;
}

const char *operator_archive_status(void) {
  if (!auth_ready()) {
    pthread_mutex_lock(&archive_mu);
    int f = archive_fail;
    pthread_mutex_unlock(&archive_mu);
    return f == 2 ? "rejected" : f == 1 ? "source_error" : "pending";
  }
  pthread_mutex_lock(&archive_mu);
  int ran = archive_ran, n = archive_n, f = archive_fail;
  pthread_mutex_unlock(&archive_mu);
  if (f == 2)
    return "rejected";
  if (f == 1)
    return "source_error";
  if (!ran)
    return "pending";
  return n ? "listed" : "unmatched";
}

void archive_health(Health *h) {
  (void)h;
  h->auth_checks = auth_ever_ready() ? h->auth_checks : 0;
}
