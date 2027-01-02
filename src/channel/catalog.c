#include "gw.h"
#include "platform/platform.h"
#ifdef GW_TEST_FEED
static int attr(const char *line, const char *key, char *dest, size_t cap) {
  char pattern[80];
  fmt(pattern, sizeof pattern, " %s=\"", key);
  const char *p = strstr(line, pattern);
  if (!p)
    return 0;
  p += strlen(pattern);
  const char *q = strchr(p, '"');
  if (!q || (size_t)(q - p) >= cap)
    return -1;
  memcpy(dest, p, q - p);
  dest[q - p] = 0;
  return 1;
}
static void clean(char *p) {
  for (; *p; p++)
    if (*p == '"' || (unsigned char)*p < 32)
      *p = ' ';
}
static bool source_ok(const char *s) {
  return (!strncmp(s, "http://", 7) || !strncmp(s, "rtsp://", 7) ||
          !strncmp(s, "rtp://", 6) || !strncmp(s, "udp://", 6)) &&
         !strpbrk(s, " \r\t\n");
}

#endif
bool assign_url(const char **dest, const char *value) {
  if (value && strlen(value) >= URL_CAP)
    return false;
  char *copy = (value && *value) ? strdup(value) : NULL;
  if (value && *value && !copy)
    return false;
  free((void *)*dest);
  *dest = copy;
  return true;
}
#ifdef GW_TEST_FEED
static Channel *append(Catalog *c) {
  if (c->n == MAX_ROWS)
    return NULL;
  if (c->n == c->capacity) {
    int capacity = c->capacity ? c->capacity * 2 : 8;
    Channel *more = realloc(c->row, capacity * sizeof *more);
    if (!more)
      return NULL;
    c->row = more;
    c->capacity = capacity;
  }
  Channel *ch = &c->row[c->n++];
  memset(ch, 0, sizeof *ch);
  return ch;
}
#endif
// Load factor <= 1/2. Indices survive realloc and keep playlist order intact.
static unsigned slot(const Catalog *c, const char *key, bool id) {
  const uint16_t *index = id ? c->ids : c->numbers;
  unsigned h = 0;
  for (const unsigned char *p = (const unsigned char *)key; *p; p++)
    h = h * 31 + *p;
  h %= 2 * MAX_ROWS;
  while (index[h]) {
    const Channel *ch = &c->row[index[h] - 1];
    if (!strcmp(id ? ch->id : ch->no, key))
      break;
    h = (h + 1) % (2 * MAX_ROWS);
  }
  return h;
}
int catalog_id(const Catalog *c, const char *id) {
  return c->ids[slot(c, id, true)] - 1;
}
const Channel *lookup(const Catalog *c, const char *no) {
  if (c && c->indexed) {
    int row = c->numbers[slot(c, no, false)] - 1;
    return row < 0 ? NULL : &c->row[row];
  }
  for (int i = 0; c && i < c->n; i++)
    if (!strcmp(c->row[i].no, no))
      return &c->row[i];
  return NULL;
}
Catalog *catalog_acquire(void) {
  pthread_mutex_lock(&mu);
  Catalog *c = catalog;
  if (c)
    c->refs++;
  pthread_mutex_unlock(&mu);
  return c;
}
static void destroy(Catalog *c) {
  if (!c)
    return;
  for (int i = 0; i < c->n; i++) {
    free((void *)c->row[i].live);
    free((void *)c->row[i].archive);
    free((void *)c->row[i].logo);
  }
  free(c->row);
  free(c);
}
void catalog_release(Catalog *c) {
  if (!c)
    return;
  pthread_mutex_lock(&mu);
  int last = !--c->refs;
  pthread_mutex_unlock(&mu);
  if (last)
    destroy(c);
}
#ifdef GW_TEST_FEED
static int read_m3u(Catalog *c, FILE *file) {
  char line[8192], meta[8192] = {0};
  while (fgets(line, sizeof line, file)) {
    if (!strchr(line, '\n') && !feof(file))
      return -1;
    char *l = trim(line);
    if (!strncmp(l, "#EXTINF:", 8)) {
      if (*meta)
        return -1;
      strcpy(meta, l);
      continue;
    }
    if (!*l || *l == '#')
      continue;
    char *info = meta;
    if (!*info || !source_ok(l))
      return -1;
    Channel *r = append(c);
    if (!r || !assign_url(&r->live, l))
      return -1;
    char logo[URL_CAP] = {0}, archive[URL_CAP] = {0};
    char chno[64] = {0}, mode[48] = {0};
    if (attr(info, "tvg-id", r->id, sizeof r->id) < 0 ||
        attr(info, "tvg-chno", chno, sizeof chno) < 0 ||
        attr(info, "tvg-logo", logo, sizeof logo) < 0 ||
        attr(info, "group-title", r->group, sizeof r->group) < 0 ||
        attr(info, "tvg-name", r->name, sizeof r->name) < 0 ||
        attr(info, "catchup", mode, sizeof mode) < 0)
      return -1;
    if (!*r->name) {
      char *comma = strrchr(info, ',');
      if (!comma || fmt(r->name, sizeof r->name, "%s", comma + 1) < 1)
        return -1;
    }
    clean(r->name);
    clean(r->group);
    char *q = strchr(l, '?');
    if (!query(q ? q + 1 : NULL, "ch", r->no, sizeof r->no)) {
      if (*chno && strlen(chno) < sizeof r->no)
        strcpy(r->no, chno);
      else
        fmt(r->no, sizeof r->no, "%d", c->n);
    }
    if (!*r->id)
      fmt(r->id, sizeof r->id, "%s", r->no);
    if (!key_ok(r->no) || !key_ok(r->id))
      return -1;
    if (!strcmp(mode, "append"))
      strcpy(archive, l);
    if (!strcmp(mode, "default") &&
        attr(info, "catchup-source", archive, sizeof archive) < 0)
      return -1;
    if (*archive && (!source_ok(archive) || !assign_url(&r->archive, archive)))
      return -1;
    if (!strncmp(logo, "http://", 7) && !strpbrk(logo, " \r\t\n") &&
        !assign_url(&r->logo, logo))
      return -1;
    for (int i = 0; i < c->n - 1; i++)
      if (!strcmp(c->row[i].no, r->no) || !strcmp(c->row[i].id, r->id))
        return -1;
    *meta = 0;
  }
  return *meta || !c->n || ferror(file) ? -1 : 0;
}
// Optional nine-column overlay. Keep the subscription's own replay URL.
static int overlay(Catalog *c) {
  if (!*cfg.channels)
    return 0;
  FILE *fp = fopen(cfg.channels, "r");
  if (!fp)
    return -1;
  char line[2048];
  bool standalone = c->n == 0;
  int rc = -1;
  while (fgets(line, sizeof line, fp)) {
    if (*line == '#' || *line == '\n')
      continue;
    char *s = line, *v[9];
    line[strcspn(line, "\r\n")] = 0;
    for (int j = 0; j < 9; j++)
      if (!(v[j] = strsep(&s, "\t")))
        goto done;
    if (s || !key_ok(v[0]) || !key_ok(v[8]))
      goto done;
    Channel *r = NULL;
    for (int i = 0; i < c->n; i++)
      if (!strcmp(c->row[i].no, v[0]) || !strcmp(c->row[i].id, v[8])) {
        r = &c->row[i];
        break;
      }
    if (standalone && r)
      goto done;
    if (!r) {
      if (!*v[5] && !standalone)
        continue;
      if (c->n >= MAX_ROWS)
        goto done;
      if (!(r = append(c)))
        goto done;
    }
#define FIELD(k, x)                                                            \
  if (fmt(r->k, sizeof r->k, "%s", v[x]) < 0)                                  \
  goto done
    FIELD(no, 0);
    FIELD(name, 1);
    FIELD(id, 8);
    FIELD(group, 7);
    FIELD(alias, 4);
    FIELD(alt, 6);
    if (!strcmp(v[3], "1")) {
      FIELD(epgid, 2);
    }
#undef FIELD
    clean(r->group);
    clean(r->name);
    char live[URL_CAP];
    if (*v[5]) {
      if (fmt(live, sizeof live, "rtp://%s", v[5]) < 0 ||
          !assign_url(&r->live, live))
        goto done;
    } else if (r->archive)
      assign_url(&r->live, NULL);
    if (!r->archive && !r->live)
      goto done;
  }
  if (!ferror(fp))
    rc = 0;
done:
  fclose(fp);
  return rc;
}
static bool same_file(const char *a, const char *b) {
  FILE *x = fopen(a, "rb"), *y = fopen(b, "rb");
  bool equal = false;
  if (x && y) {
    char u[4096], v[4096];
    for (;;) {
      size_t n = fread(u, 1, sizeof u, x), m = fread(v, 1, sizeof v, y);
      if (n != m || memcmp(u, v, n))
        break;
      if (!n) {
        equal = !ferror(x) && !ferror(y);
        break;
      }
    }
  }
  if (x)
    fclose(x);
  if (y)
    fclose(y);
  return equal;
}
#endif
// XMLTV rendering consults the catalogue only for channel icon links.
// A routine refresh with the same inputs need not evict either gzip variant.
static bool same_guide_icons(const Catalog *a, const Catalog *b) {
  if (!a || a->n != b->n)
    return false;
  for (int i = 0; i < a->n; i++) {
    const Channel *x = &a->row[i], *y = &b->row[i];
    if (strcmp(x->id, y->id) || strcmp(x->no, y->no) ||
        !!x->logo != !!y->logo || (x->logo && strcmp(x->logo, y->logo)))
      return false;
  }
  return true;
}
int build_catalog(bool cached) {
#ifdef GW_TEST_FEED
  Catalog *feed = calloc(1, sizeof *feed), *c = NULL;
  char tmp[PATH_CAP + 8];
  fmt(tmp, sizeof tmp, "%s.tmp", cfg.cache);
  bool pending = false;
  int code = 502;
  if (!feed)
    goto fail;
  if (*cfg.playlist) {
    if (!cached) {
      pending = true;
      code = save_feed(cfg.playlist, tmp);
      if (code != 200)
        goto fail;
      code = 502;
    }
    FILE *file = fopen(cached ? cfg.cache : tmp, "rb");
    if (file) {
      int rc = read_m3u(feed, file);
      fclose(file);
      if (rc)
        goto fail;
    } else if (!cached || (!builtin_mode() && !*cfg.channels))
      goto fail;
  }
  if (builtin_mode()) {
    c = calloc(1, sizeof *c);
    if (!c || platform_catalog(c, feed, !cached))
      goto fail;
  } else {
    c = feed;
    feed = NULL;
    if (overlay(c))
      goto fail;
  }
#else
  int code = 502;
  Catalog *c = calloc(1, sizeof *c);
  if (!c || platform_catalog(c, NULL, !cached))
    goto fail;
#endif
  if (c->n < cfg.min_channels)
    goto fail;
  for (int i = 0; i < c->n; i++) {
    if (c->row[i].archive)
      c->catchup++;
    unsigned a = slot(c, c->row[i].no, false);
    unsigned b = slot(c, c->row[i].id, true);
    if (c->numbers[a] || c->ids[b])
      goto fail;
    c->numbers[a] = c->ids[b] = i + 1;
  }
  c->indexed = true;
  time_t stamp = cached ? 0 : time(NULL);
#ifdef GW_TEST_FEED
  if (pending) {
    if (same_file(tmp, cfg.cache))
      unlink(tmp);
    else if (rename(tmp, cfg.cache))
      goto fail;
  }
  if (cached) {
    struct stat st;
    stamp = (*cfg.playlist && !stat(cfg.cache, &st)) ? st.st_mtime : 0;
  }
  destroy(feed);
#endif
  c->refs = 1;
  pthread_mutex_lock(&mu);
  Catalog *old = catalog;
  bool changed = old && old->n != c->n;
  for (int i = 0; old && !changed && i < c->n; i++)
    changed = strcmp(old->row[i].id, c->row[i].id) ||
              strcmp(old->row[i].epgid, c->row[i].epgid);
  catalog = c;
  if (!same_guide_icons(old, c))
    state.guide_revision++;
  state.channels = c->n;
  state.catchup = c->catchup;
  state.synced = stamp;
  pthread_mutex_unlock(&mu);
  catalog_release(old);
  if (changed && builtin_mode())
    request_guide_refresh();
  return 200;
fail:
#ifdef GW_TEST_FEED
  if (pending)
    unlink(tmp);
  destroy(feed);
#endif
  destroy(c);
  return code;
}
