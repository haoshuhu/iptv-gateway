#include "gw.h"
#include "archive/auth.h"
#include "archive/catchup.h"
#include "epg/parser.h"
#ifdef GW_TEST_AUTH
#include "archive/auth.h"
#endif

/* One bounded table.  The values are short-lived operator URLs, never written
 * to disk and never copied into a response. */
typedef struct {
  char no[16];
  char url[1024];
} Archive;
static Archive *archive;
static int archive_n;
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
static int example_window(char *start, size_t s, char *end, size_t e) {
  time_t now = time(NULL);
  struct tm tm;
  localtime_r(&now, &tm);
  tm.tm_mday -= 1;
  tm.tm_hour = 20;
  tm.tm_min = 0;
  tm.tm_sec = 0;
  tm.tm_isdst = -1;
  time_t t = mktime(&tm);
  time_t endt = t + 3 * 3600;
  struct tm a, b;
  localtime_r(&t, &a);
  localtime_r(&endt, &b);
  strftime(start, s, "%Y-%m-%d+%H:%M:%S", &a);
  strftime(end, e, "%Y-%m-%d+%H:%M:%S", &b);
  return 0;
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

static int try_one(const Channel *ch, const char *no, const char *qstart,
                   const char *qend, char *out, size_t cap) {
  char path[768], tmp[1024];
  size_t len = 0;
  char *body = malloc(65536);
  if (!body)
    return -1;
  if (fmt(path, sizeof path,
          "/iptvepg/frame1030/TVOD_URLS.jsp?channelNum=%s&startTime=%s&endTime=%s",
          no, qstart, qend) < 0) {
    free(body);
    return 0;
  }
  int status = auth_platform_get(path, body, 65536, &len);
  int rc = 0;
  if (status == -2 || status == -3)
    rc = -2;
  else if (status == -1 || status >= 500 || status == 408 || status == 429)
    rc = -1;
  else if (status == 200) {
    const char *end = body + len, *v = json_value(body, end, "playUrl");
    if (v && *v == '"' && json_decode(v, end, tmp, sizeof tmp) &&
        !strncmp(tmp, "rtsp://", 7)) {
      strip_window(tmp, out, cap);
      rc = *out ? 1 : 0;
    }
  }
  memset(body, 0, 65536);
  free(body);
  (void)ch;
  return rc;
}

static int collect(void) {
  Catalog *c = catalog_acquire();
  if (!c || c->n == 0) {
    catalog_release(c);
    return 1;
  }
  Archive *next = calloc((size_t)c->n, sizeof *next);
  if (!next) {
    catalog_release(c);
    return 0;
  }
  char start[40], end[40], qs[128], qe[128];
  example_window(start, sizeof start, end, sizeof end);
  escaped(start, qs, sizeof qs);
  escaped(end, qe, sizeof qe);
  int n = 0, invalid = 0, failed = 0;
  for (int i = 0; i < c->n && !archive_stop_flag; i++) {
    const Channel *ch = &c->row[i];
    if (ch->archive)
      continue; /* the external subscription already supplies this row */
    char url[1024];
    int rc = try_one(ch, ch->no, qs, qe, url, sizeof url);
    if (rc == 0 && ch->alt[0]) {
      char alternates[64];
      fmt(alternates, sizeof alternates, "%s", ch->alt);
      char *save = NULL;
      for (char *no = strtok_r(alternates, "/", &save); no;
           no = strtok_r(NULL, "/", &save)) {
        rc = try_one(ch, no, qs, qe, url, sizeof url);
        if (rc != 0)
          break;
      }
    }
    if (rc == -2) {
      invalid = 1;
      break;
    }
    if (rc == -1) {
      // A single channel timeout must not discard every other channel's
      // capability record.  Stop only after several consecutive transport
      // failures, which indicates the platform itself is unreachable.
      if (++failed >= 3)
        break;
      usleep(40000);
      continue;
    }
    failed = 0;
    if (rc == 1) {
      fmt(next[n].no, sizeof next[n].no, "%s", ch->no);
      fmt(next[n].url, sizeof next[n].url, "%s", url);
      n++;
    }
    usleep(40000);
  }
  int total = c->n;
  catalog_release(c);
  if (invalid) {
    free(next);
    return -2;
  }
  if (failed >= 3) {
    free(next);
    return -1;
  }
  pthread_mutex_lock(&archive_mu);
  Archive *old = archive;
  archive = next;
  archive_n = n;
  archive_ran = 1;
  archive_fail = 0;
  pthread_mutex_unlock(&archive_mu);
  free(old);
  (void)total;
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
    if (!auth_ready()) {
      for (int i = 0; i < 10 && !archive_stop_flag && !stopping; i++)
        usleep(100000);
      continue;
    }
    unsigned long version = auth_session_version();
    int rc = collect();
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
        if (rc == -2 && !retried && auth_session_version() != version) {
          retry = true;
          break;
        }
        sleep(1);
      }
      retried = retry;
    } else {
      retried = false;
      for (int i = 0; i < cfg.refresh && !archive_stop_flag && !stopping; i++)
        usleep(1000000);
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

int archive_count(void) {
  if (!auth_ready())
    return 0;
  pthread_mutex_lock(&archive_mu);
  int n = archive_n;
  pthread_mutex_unlock(&archive_mu);
  return n;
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
static const char *find_url(const Channel *ch, char *out, size_t cap) {
  if (!ch)
    return NULL;
  pthread_mutex_lock(&archive_mu);
  for (int i = 0; i < archive_n; i++)
    if (!strcmp(archive[i].no, ch->no)) {
      fmt(out, cap, "%s", archive[i].url);
      pthread_mutex_unlock(&archive_mu);
      return out;
    }
  pthread_mutex_unlock(&archive_mu);
  return NULL;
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
  int rc = try_one(ch, ch->no, qs, qe, out, cap);
  if (rc == 0 && ch->alt[0]) {
    char alternates[64];
    fmt(alternates, sizeof alternates, "%s", ch->alt);
    char *save = NULL;
    for (char *no = strtok_r(alternates, "/", &save); no;
         no = strtok_r(NULL, "/", &save)) {
      rc = try_one(ch, no, qs, qe, out, cap);
      if (rc != 0)
        break;
    }
  }
  return rc;
}

int archive_stream_url(const Channel *ch, const char *q, char *url, size_t len,
                       time_t now) {
  if (!auth_ready())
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
  // Resolve the operator URL for the exact requested window.  A previously
  // harvested base remains a fallback only; on-demand resolution avoids
  // advertising a stale time-bound token and is still independent of auth
  // renewal (login is never triggered from this path).
  int fresh = fresh_base(ch, begin, finish, base, sizeof base);
  if (fresh == -2)
    return 503;
  if (fresh != 1 && !find_url(ch, base, sizeof base))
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
