#include "parser.h"
#include "platform/platform.h"

typedef struct {
  char no[16], id[64], epg[64], name[128], alias[128];
  bool logo;
} Row;

static Row *snapshot(int *count) {
  pthread_mutex_lock(&mu);
  *count = catalog ? catalog->n : 0;
  Row *rows = calloc(*count, sizeof *rows);
  if (rows)
    for (int i = 0; i < *count; i++) {
      Row *r = &rows[i];
      Channel *c = &catalog->row[i];
      strcpy(r->no, c->no);
      strcpy(r->id, c->id);
      strcpy(r->epg, c->epgid);
      strcpy(r->name, c->name);
      strcpy(r->alias, c->alias);
      r->logo = c->logo != NULL;
    }
  pthread_mutex_unlock(&mu);
  return rows;
}
static bool day_address(char *out, size_t cap, const char *date,
                        const char *id) {
  const char *p = platform.day;
  size_t used = 0;
  while (*p) {
    const char *s = p;
    size_t k = 1;
    if (!strncmp(p, "{date}", 6)) {
      s = date;
      p += 6;
      k = strlen(s);
    } else if (!strncmp(p, "{id}", 4)) {
      s = id;
      p += 4;
      k = strlen(s);
    } else
      p++;
    if (used + k >= cap)
      return false;
    memcpy(out + used, s, k);
    used += k;
  }
  out[used] = 0;
  return true;
}
static bool field(const char *p, const char *e, const char *name, char *out,
                  size_t size) {
  const char *v = json_value(p, e, name);
  return v && *v == '"' && json_decode(v, e, out, size) && *out;
}
static bool timestamp(char *out, const char *in) {
  int y, m, d, h, mm, s;
  if (sscanf(in, "%4d-%2d-%2d %2d:%2d:%2d", &y, &m, &d, &h, &mm, &s) != 6)
    return false;
  return fmt(out, 16, "%04d%02d%02d%02d%02d%02d", y, m, d, h, mm, s) == 14;
}
static int write_programmes(gzFile f, Row *r, const char *data, size_t n) {
  const char *end = data + n, *p = json_value(data, end, "programs");
  if (!p)
    return 0;
  while (p < end && *p != '[')
    p++;
  if (p == end)
    return 0;
  int written = 0;
  p++;
  int offset = abs(cfg.utc_offset);
  char zone[16];
  fmt(zone, sizeof zone, "%c%02d%02d", cfg.utc_offset < 0 ? '-' : '+',
      offset / 60, offset % 60);
  while (p < end) {
    while (p < end && (*p == ',' || isspace((unsigned char)*p)))
      p++;
    if (p == end || *p != '{')
      break;
    const char *e = json_object_end(p, end);
    if (!e)
      break;
    char title[640], x[3900], from[36], to[36], b[16], z[16];
    if (field(p, e, "text", title, sizeof title) &&
        field(p, e, "starttime", from, sizeof from) &&
        field(p, e, "endtime", to, sizeof to) && timestamp(b, from) &&
        timestamp(z, to) && strcmp(z, b) > 0) {
      xml_escape(title, x, sizeof x);
      if (gzprintf(f,
                   "  <programme channel=\"%s\" start=\"%s %s\" stop=\"%s "
                   "%s\"><title lang=\"zh\">%s</title></programme>\n",
                   r->id, b, zone, z, zone, x) <= 0)
        return -1;
      written++;
    }
    p = e + 1;
  }
  return written;
}
static int emit_day(gzFile f, Row *r, const char *date) {
  char url[URL_CAP];
  if (!day_address(url, sizeof url, date, r->epg))
    return -1;
  unsigned char *data = NULL;
  size_t len;
  int code = fetch_bytes(url, &data, 768U * 1024, &len);
  int count = code == 200 && len ? write_programmes(f, r, (char *)data, len)
              : code == 404      ? 0
                                 : -1;
  free(data);
  return count;
}
static int from_days(const char *tmp, time_t start) {
  int n;
  Row *rows = snapshot(&n);
  if (!rows || !n) {
    free(rows);
    return -1;
  }
  gzFile g = gzopen(tmp, "wb6");
  if (!g) {
    free(rows);
    return -1;
  }
  gzputs(g, "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<tv "
            "generator-info-name=\"iptv-gateway\">\n");
  for (int i = 0; i < n; i++) {
    Row *r = &rows[i];
    char name[1024];
    xml_escape(r->name, name, sizeof name);
    gzprintf(g, "  <channel id=\"%s\"><display-name>%s</display-name>", r->id,
             name);
    if (r->logo)
      gzprintf(g, "<icon src=\"gateway-logo/%s\"/>", r->no);
    char *a = r->alias, *alias;
    while ((alias = strsep(&a, ";")))
      if (*alias) {
        xml_escape(alias, name, sizeof name);
        gzprintf(g, "<display-name>%s</display-name>", name);
      }
    gzputs(g, "</channel>\n");
  }
  int fail = 0, rc = 0;
  for (int i = 0; i < n && !rc; i++)
    if (key_ok(rows[i].epg)) {
      for (int d = -cfg.epg_days_back; d <= cfg.epg_days_ahead; d++) {
        if (stopping || time(NULL) - start >= cfg.epg_deadline) {
          rc = -1;
          break;
        }
        time_t t = start + d * 86400;
        struct tm tm;
        localtime_r(&t, &tm);
        char day[16];
        strftime(day, sizeof day, "%Y-%m-%d", &tm);
        if (emit_day(g, &rows[i], day) < 0)
          fail++;
        else
          fail = 0;
        if (fail >= cfg.max_failures) {
          rc = -1;
          break;
        }
      }
    }
  free(rows);
  gzputs(g, "</tv>\n");
  if (gzclose(g) != Z_OK)
    rc = -1;
  return rc;
}
// Scan the published file on restart as well. gzopen accepts plain XMLTV too.
static int inspect(const char *path, bool publish) {
  gzFile f = gzopen(path, "rb");
  if (!f)
    return -1;
  int c = 0, p = 0;
  bool done = false;
  char buf[32768];
  while (gzgets(f, buf, sizeof buf)) {
    for (char *s = buf; (s = strchr(s, '<')); s++) {
      if (!strncmp(s, "<channel ", 9))
        c++;
      if (!strncmp(s, "<programme ", 11))
        p++;
      if (!strncmp(s, "</tv>", 5))
        done = true;
    }
  }
  if (gzclose(f) != Z_OK || !done || c < cfg.min_channels ||
      p < cfg.min_programmes)
    return -1;
  struct stat st;
  if (stat(path, &st) || (publish && rename(path, cfg.guide)))
    return -1;
  pthread_mutex_lock(&mu);
  state.epg_channels = c;
  state.programmes = p;
  state.epg_at = st.st_mtime;
  pthread_mutex_unlock(&mu);
  return 0;
}
int guide_restore(void) { return inspect(cfg.guide, false); }
int guide_build(void) {
  time_t t = time(NULL);
  char tmp[PATH_CAP + 8];
  fmt(tmp, sizeof tmp, "%s.tmp", cfg.guide);
  int rc = -1;
#ifdef GW_TEST_FEED
  if (*cfg.xmltv)
    rc = save_source(cfg.xmltv, tmp, t + cfg.epg_deadline);
  else
#endif
  if (*platform.day)
    rc = from_days(tmp, t);
  if (!rc && time(NULL) - t <= cfg.epg_deadline && inspect(tmp, true) == 0)
    return 0;
  unlink(tmp);
  return -1;
}
static int emit(int fd, gzFile z, const char *s, size_t n) {
  if (!n)
    return 0;
  return z ? (gzwrite(z, s, (unsigned)n) == (int)n ? 0 : -1)
           : write_all(fd, s, n);
}
void guide_get(int fd, bool gzip, bool v6) {
  char host[320];
  if (origin(v6, host, sizeof host) < 0) {
    error_response(fd, 503);
    return;
  }
  gzFile f = gzopen(cfg.guide, "rb");
  if (!f) {
    error_response(fd, 503);
    return;
  }
  Catalog *list = catalog_acquire();
  int n = list ? list->n : 0;
  Channel *rows = list ? list->row : NULL;
  char head[256];
  int len = fmt(head, sizeof head,
                "HTTP/1.1 200 OK\r\nContent-Type: %s\r\nCache-Control: "
                "private, no-store\r\nConnection: close\r\n\r\n",
                gzip ? "application/gzip" : "application/xml; charset=utf-8");
  gzFile z = NULL;
  if (gzip) {
    int copy = fcntl(fd, F_DUPFD_CLOEXEC, 0);
    if (copy >= 0) {
#ifdef GW_ROUTER
      z = gzdopen(copy, "wb1");
#else
      z = gzdopen(copy, "wb3");
#endif
      if (!z)
        close(copy);
    }
  }
  if (!rows || (gzip && !z) || write_all(fd, head, len))
    goto out;
  // Preserve the XML verbatim except for channel icons. Tags may span
  // lines, and compact XMLTV often contains multiple channels per line.
  char line[32768];
  int current = -1;
  size_t used = 0;
  for (;;) {
    int got = gzread(f, line + used, (unsigned)(sizeof line - 1 - used));
    if (got <= 0)
      break;
    used += (size_t)got;
    line[used] = 0;
    char *cursor = line, *start = line, *tag;
    while ((tag = strchr(cursor, '<'))) {
      char *end = strchr(tag, '>');
      if (!end) {
        cursor = tag;
        break;
      }
      if (!strncmp(tag, "<channel ", 9)) {
        current = -1;
        *end = 0;
        char *id = strstr(tag, " id=\"");
        if (id) {
          id += 5;
          size_t k = strcspn(id, "\"");
          for (int i = 0; i < n; i++)
            if (strlen(rows[i].id) == k && !memcmp(rows[i].id, id, k)) {
              current = i;
              break;
            }
        }
        *end = '>';
      } else if (!strncmp(tag, "</channel>", 10))
        current = -1;
      else if (current >= 0 && !strncmp(tag, "<icon ", 6) && end[-1] == '/') {
        if (emit(fd, z, start, tag - start))
          goto out;
        if (rows[current].logo) {
          char icon[URL_CAP * 6 + 256], address[URL_CAP + 512],
              escaped[URL_CAP * 6];
          if (logo_address(address, sizeof address, host, &rows[current],
                           needs_token(v6)) < 0)
            goto out;
          xml_escape(address, escaped, sizeof escaped);
          int l = fmt(icon, sizeof icon, "<icon src=\"%s\"/>", escaped);
          if (l < 0 || emit(fd, z, icon, l))
            goto out;
        }
        start = end + 1;
      }
      cursor = end + 1;
    }
    char *limit = tag ? cursor : line + used;
    if (limit == line || emit(fd, z, start, limit - start))
      goto out;
    used -= limit - line;
    memmove(line, limit, used);
  }
out:
  catalog_release(list);
  if (z)
    gzclose(z);
  gzclose(f);
}
