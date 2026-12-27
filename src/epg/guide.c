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
  uint32_t crc = (uint32_t)crc32(0L, Z_NULL, 0);
  uint64_t bytes = 0;
  char buf[32768];
  size_t kept = 0;
  int got;
  while ((got = gzread(f, buf + kept, (unsigned)(sizeof buf - kept - 1))) > 0) {
    crc = (uint32_t)crc32(crc, (const unsigned char *)buf + kept, (uInt)got);
    bytes += (unsigned)got;
    size_t n = kept + (size_t)got;
    buf[n] = 0;
    kept = 0;
    for (char *s = buf; (s = strchr(s, '<')); s++) {
      if (!strncmp(s, "<channel ", 9))
        c++;
      else if (!strncmp(s, "<programme ", 11))
        p++;
      else if (!strncmp(s, "</tv>", 5))
        done = true;
      else if (buf + n - s < 11 &&
               (!strncmp(s, "<channel ", buf + n - s) ||
                !strncmp(s, "<programme ", buf + n - s) ||
                !strncmp(s, "</tv>", buf + n - s))) {
        // A tag may straddle reads. Count only the new bytes in the CRC.
        kept = (size_t)(buf + n - s);
        memmove(buf, s, kept);
        break;
      }
    }
  }
  // gzclose_r alone does not report a previous CRC or data error.
  int err;
  gzerror(f, &err);
  if (gzclose(f) != Z_OK || got < 0 || err != Z_OK || !done ||
      c < cfg.min_channels || p < cfg.min_programmes)
    return -1;
  struct stat st;
  if (stat(path, &st) || (publish && rename(path, cfg.guide)))
    return -1;
  pthread_mutex_lock(&mu);
  state.epg_channels = c;
  state.programmes = p;
  state.epg_at = st.st_mtime;
  state.guide_crc = crc;
  state.guide_bytes = bytes;
  state.guide_revision++;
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
static int guide_header(int fd, bool gzip) {
  char head[256];
  int len = fmt(head, sizeof head,
                "HTTP/1.1 200 OK\r\nContent-Type: %s\r\nCache-Control: "
                "private, no-store\r\nConnection: close\r\n\r\n",
                gzip ? "application/gzip" : "application/xml; charset=utf-8");
  return write_all(fd, head, len);
}
// One producer per address family. Never hold the slot lock during socket I/O.
// Readers retain their snapshot even if a refresh publishes a newer one.
#if defined(GW_ROUTER_GUIDE_CACHE)
#define GUIDE_LIMIT (1024U * 1024)
#define GUIDE_LEVEL 1
#elif !defined(GW_ROUTER)
#define GUIDE_LIMIT (2U * 1024 * 1024)
#define GUIDE_LEVEL 3
#endif
#ifdef GUIDE_LIMIT
typedef struct {
  unsigned refs;
  size_t size;
  char etag[48];
  unsigned char data[];
} Body;
typedef struct {
  pthread_mutex_t lock;
  char host[320];
  uint64_t revision;
  Body *body;
} Slot;
static Slot slots[2] = {{.lock = PTHREAD_MUTEX_INITIALIZER},
                        {.lock = PTHREAD_MUTEX_INITIALIZER}};
static void release_body(Body *body) {
  if (body && !--body->refs)
    free(body);
}
// GET uses weak comparison. Only inspect complete header lines, never the URL.
static bool matches_etag(const char *headers, const char *etag) {
  const char *line = strstr(headers, "\r\n");
  while (line && line[2] != '\r') {
    line += 2;
    const char *end = strstr(line, "\r\n");
    if (!end)
      break;
    if (!strncasecmp(line, "If-None-Match:", 14)) {
      const char *p = line + 14;
      while (p < end) {
        p += strspn(p, " \t,");
        if (p >= end)
          break;
        if (*p == '*')
          return true;
        if (!strncmp(p, "W/", 2))
          p += 2;
        if (*p != '"')
          break;
        const char *close = strchr(p + 1, '"');
        if (!close || close >= end)
          break;
        if ((size_t)(close + 1 - p) == strlen(etag) && !memcmp(p, etag, strlen(etag)))
          return true;
        p = close + 1;
      }
    }
    line = end;
  }
  return false;
}
static void send_body(int fd, Slot *slot, Body *body, const char *headers) {
  bool unchanged = matches_etag(headers, body->etag);
  char head[256];
  int n = fmt(head, sizeof head,
              "HTTP/1.1 %s\r\nETag: W/%s\r\nCache-Control: private, no-cache\r\n"
              "Connection: close\r\n\r\n",
              unchanged ? "304 Not Modified" : "200 OK\r\nContent-Type: application/gzip",
              body->etag);
  if (n > 0 && !write_all(fd, head, n) && !unchanged)
    write_all(fd, body->data, body->size);
  pthread_mutex_lock(&slot->lock);
  release_body(body);
  pthread_mutex_unlock(&slot->lock);
}
#endif

typedef struct {
  int fd;
  gzFile file;
#ifdef GUIDE_LIMIT
  Slot *slot;
  Body *body;
  unsigned capacity;
  z_stream stream;
#endif
} Output;

#ifdef GUIDE_LIMIT
// A guide larger than the cache limit keeps streaming without another pass.
static int compress_part(Output *out, const char *s, size_t n, int flush) {
  z_stream *z = &out->stream;
  z->next_in = (Bytef *)s;
  z->avail_in = (unsigned)n;
  do {
    int rc = deflate(z, flush);
    if (rc != Z_OK && rc != Z_STREAM_END)
      return -1;
    if (!z->avail_out) {
      if (out->slot) {
        pthread_mutex_unlock(&out->slot->lock);
        out->slot = NULL;
        if (guide_header(out->fd, true))
          return -1;
      }
      if (write_all(out->fd, out->body->data, out->capacity))
        return -1;
      if (out->capacity == GUIDE_LIMIT) {
        Body *small = realloc(out->body, sizeof(Body) + 32768);
        if (small)
          out->body = small;
        out->capacity = 32768;
      }
      z->next_out = out->body->data;
      z->avail_out = out->capacity;
    }
    if (rc == Z_STREAM_END)
      break;
  } while (z->avail_in || flush == Z_FINISH);
  return 0;
}
#endif
static int emit(Output *out, const char *s, size_t n) {
  if (!n)
    return 0;
#ifdef GUIDE_LIMIT
  if (out->body)
    return compress_part(out, s, n, Z_NO_FLUSH);
#endif
  return out->file ? (gzwrite(out->file, s, (unsigned)n) == (int)n ? 0 : -1)
                   : write_all(out->fd, s, n);
}
static int render_guide(Output *out, gzFile f, const char *host,
                        const Catalog *list, bool v6) {
  int n = list->n;
  const Channel *rows = list->row;
  // Preserve the XML verbatim except for channel icons. Tags may span
  // lines, and compact XMLTV often contains multiple channels per line.
  char line[32768];
  int current = -1;
  size_t used = 0;
  for (;;) {
    int got = gzread(f, line + used, (unsigned)(sizeof line - 1 - used));
    if (got <= 0)
      return got == 0 && gzeof(f) && !used ? 0 : -1;
    used += (size_t)got;
    line[used] = 0;
    // Programme-only blocks need no XML tag walk. Preserve a split
    // "<channel " opener for the next read, including compact XMLTV.
    if (current < 0 && !strstr(line, "<channel ")) {
      size_t cut = used;
      char *tail = strrchr(line + (used > 8 ? used - 8 : 0), '<');
      if (tail && !strncmp(tail, "<channel ", line + used - tail))
        cut = (size_t)(tail - line);
      if (emit(out, line, cut))
        return -1;
      used -= cut;
      memmove(line, line + cut, used);
      continue;
    }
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
        if (emit(out, start, tag - start))
          return -1;
        if (rows[current].logo) {
          char icon[URL_CAP * 6 + 256], address[URL_CAP + 512],
              escaped[URL_CAP * 6];
          if (logo_address(address, sizeof address, host, &rows[current],
                           needs_token(v6)) < 0)
            return -1;
          xml_escape(address, escaped, sizeof escaped);
          int l = fmt(icon, sizeof icon, "<icon src=\"%s\"/>", escaped);
          if (l < 0 || emit(out, icon, l))
            return -1;
        }
        start = end + 1;
      }
      cursor = end + 1;
    }
    char *limit = tag ? cursor : line + used;
    if (limit == line || emit(out, start, limit - start))
      return -1;
    used -= limit - line;
    memmove(line, limit, used);
  }
}

void guide_get(int fd, bool gzip, bool v6, const char *headers) {
#ifndef GUIDE_LIMIT
  (void)headers;
#endif
  char host[320];
  if (origin(v6, host, sizeof host) < 0) {
    error_response(fd, 503);
    return;
  }
  Output out = {.fd = fd};
#ifdef GUIDE_LIMIT
  uint64_t revision = 0;
  if (gzip) {
    Slot *slot = &slots[v6];
    pthread_mutex_lock(&slot->lock);
    pthread_mutex_lock(&mu);
    revision = state.guide_revision;
    pthread_mutex_unlock(&mu);
    if (slot->body && revision == slot->revision && !strcmp(slot->host, host)) {
      Body *hit = slot->body;
      hit->refs++;
      pthread_mutex_unlock(&slot->lock);
      send_body(fd, slot, hit, headers);
      return;
    }
    release_body(slot->body);
    slot->body = NULL;
    out.slot = slot;
  }
#endif
  gzFile f = gzopen(cfg.guide, "rb");
  Catalog *list = catalog_acquire();
  if (!f || !list || !list->row)
    goto fail;
#ifdef GUIDE_LIMIT
  if (gzip) {
    out.body = malloc(sizeof(Body) + GUIDE_LIMIT);
    if (out.body && deflateInit2(&out.stream, GUIDE_LEVEL, Z_DEFLATED, 15 + 16, 8,
                                 Z_DEFAULT_STRATEGY) == Z_OK) {
      out.stream.next_out = out.body->data;
      out.capacity = out.stream.avail_out = GUIDE_LIMIT;
      int rc = render_guide(&out, f, host, list, v6);
      if (!rc)
        rc = compress_part(&out, NULL, 0, Z_FINISH);
      deflateEnd(&out.stream);
      out.body->size = out.capacity - out.stream.avail_out;
      if (!out.slot) {
        if (!rc)
          write_all(fd, out.body->data, out.body->size);
        free(out.body);
        goto done;
      }
      if (rc) {
        free(out.body);
        goto fail;
      }
      Slot *slot = out.slot;
      Body *small = realloc(out.body, sizeof(Body) + out.body->size);
      Body *body = small ? small : out.body;
      // Use the rendered bytes, including the family-specific icon links.
      // A catalogue refresh that leaves the document identical keeps its tag.
      fmt(body->etag, sizeof body->etag, "\"%zx-%08lx-%08lx\"", body->size,
          crc32(0, body->data, (uInt)body->size),
          adler32(1, body->data, (uInt)body->size));
      body->refs = 2;
      slot->body = body;
      slot->revision = revision;
      strcpy(slot->host, host);
      pthread_mutex_unlock(&slot->lock);
      send_body(fd, slot, body, headers);
      goto done;
    }
    free(out.body);
    out.body = NULL;
    pthread_mutex_unlock(&out.slot->lock);
    out.slot = NULL;
  }
#endif
  if (gzip) {
    int copy = fcntl(fd, F_DUPFD_CLOEXEC, 0);
    if (copy < 0)
      goto fail;
    out.file = gzdopen(copy, "wb1");
    if (!out.file) {
      close(copy);
      goto fail;
    }
  }
  if (!guide_header(fd, gzip))
    render_guide(&out, f, host, list, v6);
  if (out.file)
    gzclose(out.file);
  goto done;
fail:
#ifdef GUIDE_LIMIT
  if (out.slot)
    pthread_mutex_unlock(&out.slot->lock);
#endif
  error_response(fd, 503);
done:
  catalog_release(list);
  if (f)
    gzclose(f);
}
