#include "archive/catchup.h"
#include "gw.h"
void playlist_get(int fd, bool v6, Access access) {
  char host[320], token[150] = "";
  if (origin(v6, access, host, sizeof host) < 0) {
    error_response(fd, 503);
    return;
  }
  bool gated = access == TOKEN;
  if (gated)
    fmt(token, sizeof token, "&token=%s", cfg.access_token);
  pthread_mutex_lock(&mu);
  uint32_t crc = state.guide_crc;
  uint64_t bytes = state.guide_bytes;
  pthread_mutex_unlock(&mu);
  char version[32];
  fmt(version, sizeof version, "%08x-%llx", (unsigned)crc,
      (unsigned long long)bytes);
  Catalog *list = catalog_acquire();
  if (!list || !list->n) {
    catalog_release(list);
    error_response(fd, 503);
    return;
  }
  int copy = dup(fd);
  FILE *f = copy < 0 ? NULL : fdopen(copy, "w");
  if (!f) {
    if (copy >= 0)
      close(copy);
    catalog_release(list);
    error_response(fd, 503);
    return;
  }
  fputs("HTTP/1.1 200 OK\r\nContent-Type: audio/x-mpegurl; "
        "charset=utf-8\r\nCache-Control: private, no-store\r\nConnection: "
        "close\r\n\r\n",
        f);
  fprintf(f,
          "#EXTM3U url-tvg=\"%s/epgiptv.gz?v=%s%s\" "
          "x-tvg-url=\"%s/epgiptv.gz?v=%s%s\"\n",
          host, version, token, host, version, token);
  bool flags[MAX_ROWS];
  archive_flags(list, flags);
  int count = list->n;
  for (int i = 0; i < count; i++) {
    const Channel *r = &list->row[i];
    fprintf(f,
            "#EXTINF:-1 tvg-id=\"%s\" tvg-chno=\"%s\" tvg-name=\"%s\" "
            "group-title=\"%s\"",
            r->id, *r->number ? r->number : r->id, r->name, r->group);
    char icon[URL_CAP + 512];
    if (logo_address(icon, sizeof icon, host, r, gated) >= 0)
      fprintf(f, " tvg-logo=\"%s\"", icon);
    if (flags[i])
      fprintf(f,
              " catchup=\"append\" catchup-source=\"&b=$"
              "{(b)yyyyMMddHHmmss}&e=$"
              "{(e)yyyyMMddHHmmss}&d=%d\"",
              cfg.default_duration);
    fprintf(f, ",%s\n%s/%s?ch=%s%s\n", r->name, host, v6 ? "tv6" : "tv", r->no,
            token);
  }
  fclose(f);
  catalog_release(list);
}
static int localstamp(time_t t, char *s) {
  struct tm tm;
  return localtime_r(&t, &tm) && strftime(s, 16, "%Y%m%d%H%M%S", &tm) == 14
             ? 0
             : -1;
}
static time_t parse_time(const char *s) {
  if (strlen(s) != 14 || strspn(s, "0123456789") != 14)
    return -1;
  struct tm t = {.tm_isdst = -1};
  char check[16];
  if (sscanf(s, "%4d%2d%2d%2d%2d%2d", &t.tm_year, &t.tm_mon, &t.tm_mday,
             &t.tm_hour, &t.tm_min, &t.tm_sec) != 6)
    return -1;
  t.tm_year -= 1900;
  t.tm_mon--;
  time_t res = mktime(&t);
  return res < 0 || localstamp(res, check) || strcmp(s, check) ? -1 : res;
}
int stream_url(const Channel *ch, const char *q, char *url, size_t len,
               time_t now) {
  char b[32], e[32], d[32];
  // Treat an invalid explicit time as an error, never as a live request.
  for (const char *part = q; part && *part;) {
    const char *next = strchr(part, '&');
    size_t size = next ? (size_t)(next - part) : strlen(part);
    if (size >= 2 && strchr("bed", part[0]) && part[1] == '=' &&
        size - 2 >= sizeof b)
      return 400;
    part = next ? next + 1 : NULL;
  }
  bool has = query(q, "b", b, sizeof b);
  if (!has && ch->live)
    return fmt(url, len, "%s", ch->live) < 0 ? 400 : 200;
  if (!ch->archive && !archive_available(ch))
    return 404;
  // Both replay providers share the same window and duration validation.
  time_t begin = has ? parse_time(b) : now - cfg.fallback_offset;
  if (begin < 0 || localstamp(begin, b))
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
  time_t end = query(q, "e", e, sizeof e) ? parse_time(e) : begin + duration;
  if (end <= begin || end - begin > cfg.max_duration || localstamp(end, e))
    return 400;
  if (!ch->archive)
    return archive_stream_url(ch, begin, end, b, e, url, len);
  return fmt(url, len, "%s%cb=%s&e=%s&d=%ld", ch->archive,
             strchr(ch->archive, '?') ? '&' : '?', b, e,
             (long)(end - begin)) < 0
             ? 400
             : 200;
}
