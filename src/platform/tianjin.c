#include "epg/parser.h"
#include "platform.h"

// Only shared Tianjin Unicom metadata goes here. Never store individual
// profiles.
#define ORIGIN "http://10.3.6.14:4000"
static const Station stations[] = {
#include "stations.inc"
};
_Static_assert(sizeof stations / sizeof stations[0] <= MAX_ROWS,
               "Allow a replay flag per station");
_Static_assert(sizeof stations / sizeof stations[0] <= PLATFORM_IMAGES,
               "Allow a logo slot per station");
const PlatformConfig platform = {
    .index =
        ORIGIN "/pub/dataSource/ChannelPlatform/1100000142/index.js?v=11813",
    .day =
        ORIGIN "/pub/json/{date}/{id}_calibrated.js?from=xxlgetChannelPrograms",
    .picture = ORIGIN "/pic/",
    .collection = "channnelInfo",
    .epg_key = "channelId",
    .name_key = "channelName",
    .pic_key = "picUrl",
    .variant_key = "mixNum",
    .types = {"type58", "type0", "type100", "type2", "type1"},
    .stations = stations,
    .count = sizeof stations / sizeof stations[0]};
bool builtin_mode(void) {
#ifdef GW_TEST_FEED
  return !strcmp(cfg.catalogue, "tianjin");
#else
  return true;
#endif
}

// Immutable after configure(). Keep the XMLTV id stable even across restarts.
static char numbers[sizeof stations / sizeof stations[0]][DISPLAY_CAP];
int configure_numbers(void) {
  char spec[sizeof cfg.channel_numbers];
  strcpy(spec, cfg.channel_numbers);
  memset(numbers, 0, sizeof numbers);
  if (strcmp(spec, "builtin")) {
    char *cursor = spec, *item;
    while ((item = strsep(&cursor, ","))) {
      char *no = strsep(&item, ":");
      size_t len = item ? strlen(item) : 0;
      if ((len != 3 && len != 4) || strspn(item, "0123456789") != len ||
          (len == 4 && item[0] == '0'))
        return -1;
      size_t i = 0;
      while (i < platform.count && strcmp(no, stations[i].no))
        i++;
      if (i == platform.count || numbers[i][0])
        return -1;
      strcpy(numbers[i], item);
    }
  }
  // Check final assignments so that swapping two numbers is allowed.
  for (size_t i = 0; i < platform.count; i++) {
    if (!numbers[i][0] &&
        fmt(numbers[i], sizeof numbers[i], "%s", stations[i].display) < 0)
      return -1;
    for (size_t j = 0; j < i; j++)
      if (!strcmp(numbers[i], numbers[j]))
        return -1;
  }
  return 0;
}

static bool string_field(const char *p, const char *e, const char *k, char *out,
                         size_t cap) {
  const char *v = json_value(p, e, k);
  return v && *v == '"' && json_decode(v, e, out, cap) && *out;
}
static bool safe_path(const char *path) {
  return *path && !strstr(path, "..") &&
         strspn(path, "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrst"
                      "uvwxyz_-./") == strlen(path);
}
static bool picture(const char *p, const char *end, char *path, size_t cap) {
  const char *v = json_value(p, end, platform.pic_key);
  if (!v || *v != '{')
    return false;
  const char *close = json_object_end(v, end);
  if (!close)
    return false;
  for (size_t i = 0; i < 5; i++)
    if (string_field(v, close, platform.types[i], path, cap) && safe_path(path))
      return true;
  return false;
}
// channnelInfo also contains retired services. Only the two published
// number lists describe the current lineup. Never use our display overrides.
typedef struct {
  char no[16];
  const char *begin, *end;
} Item;

static const char *spaces(const char *p, const char *end) {
  while (p < end && isspace((unsigned char)*p))
    p++;
  return p;
}

static int vnum(const char *s) {
  size_t n = strlen(s);
  return n && n <= 4 && strspn(s, "0123456789") == n ? atoi(s) : -1;
}

static const char *read_numbers(const char *p, const char *end,
                                unsigned char *seen, unsigned bit) {
  if (!p || p >= end || *p++ != '[')
    return NULL;
  p = spaces(p, end);
  while (p < end && *p == '"') {
    char key[8];
    p = json_decode(p, end, key, sizeof key);
    int k = p ? vnum(key) : -1;
    if (k < 0 || (seen[k] & bit))
      return NULL;
    seen[k] |= bit;
    p = spaces(p, end);
    if (p < end && *p == ']')
      return p + 1;
    if (p == end || *p++ != ',')
      return NULL;
    p = spaces(p, end);
  }
  return NULL;
}

static bool read_lineup(Catalog *c, const char *data, const char *end,
                        const Item *items, int count) {
  const char *root = memchr(data, '{', (size_t)(end - data));
  const char *last = root ? json_object_end(root, end) : NULL;
  if (!last || !c->n || c->n > MAX_ROWS)
    return false;
  char version[10];
  if (!string_field(root, last, "version", version, sizeof version) ||
      strspn(version, "0123456789") != strlen(version))
    return false;
  unsigned revision = (unsigned)atoi(version);
  if (!revision || revision < c->lineup_version)
    return false;
  const char *map = json_value(root, last, "vnumMap");
  const char *stop = map && *map == '{' ? json_object_end(map, last) : NULL;
  const char *groups = json_value(root, last, "displayList");
  const char *all = json_value(root, last, "vnums");
  if (!stop || !groups || *groups != '[' || !all || all >= groups)
    return false;
  unsigned char seen[10000] = {0};
  if (!read_numbers(all, groups, seen, 1))
    return false;
  const char *p = spaces(groups + 1, last);
  while (p < last && *p == '{') {
    const char *close = json_object_end(p, last);
    if (!close || !read_numbers(json_value(p, close, "vnums"), close, seen, 2))
      return false;
    p = spaces(close + 1, last);
    if (p < last && *p == ']')
      break;
    if (p == last || *p++ != ',')
      return false;
    p = spaces(p, last);
    if (p == last || *p != '{')
      return false;
  }
  if (p == last || *p != ']')
    return false;
  int listed = 0;
  for (size_t i = 0; i < sizeof seen; i++) {
    if (seen[i] == 3)
      listed++;
    else if (seen[i])
      return false;
  }
  if (listed < c->n * 9 / 10)
    return false;
  bool omit[MAX_ROWS] = {false};
  int missing = 0;
  for (int i = 0; i < c->n; i++) {
    const Channel *ch = &c->row[i];
    const Item *x = NULL;
    for (int j = 0; j < count; j++)
      if (!strcmp(items[j].no, ch->no)) {
        if (x)
          return false;
        x = &items[j];
      }
    char number[8], mapped[16], id[64];
    if (!x || !string_field(x->begin, x->end, "vnum", number, sizeof number) ||
        !string_field(x->begin, x->end, platform.epg_key, id, sizeof id) ||
        strcmp(id, ch->epgid))
      return false;
    if (!strcmp(number, "NULL")) {
      omit[i] = ch->withdrawn; // supplemental services have no public number
      continue;
    }
    int k = vnum(number);
    if (k < 0 || !string_field(map, stop, number, mapped, sizeof mapped) ||
        strcmp(mapped, ch->no))
      return false;
    omit[i] = !seen[k];
    missing += omit[i];
  }
  // A partial regional response must not erase a large part of the catalogue.
  if (missing > c->n / 10 || c->n - missing < cfg.min_channels)
    return false;
  c->lineup_version = revision;
  for (int i = 0; i < c->n; i++)
    c->row[i].withdrawn = omit[i];
  return true;
}

// Only apply a complete index. A malformed refresh keeps the compiled mapping.
int parse_index(Catalog *c, const char *data, size_t len) {
  const char *end = data + len, *p = json_value(data, end, platform.collection);
  if (!p || *p != '{')
    return -1;
  const char *stop = json_object_end(p, end);
  if (!stop)
    return -1;
  Item *items = calloc(1024, sizeof *items);
  if (!items)
    return -1;
  int num = 0, found = 0;
  p++;
  while (p < stop) {
    while (p < stop && (*p == ',' || isspace((unsigned char)*p)))
      p++;
    if (p >= stop || *p == '}')
      break;
    if (num >= 1024 || *p != '"')
      goto bad;
    Item *it = &items[num++];
    p = json_decode(p, stop, it->no, sizeof it->no);
    if (!p)
      goto bad;
    while (p < stop && (*p == ':' || isspace((unsigned char)*p)))
      p++;
    if (p >= stop || *p != '{')
      goto bad;
    it->begin = p;
    it->end = json_object_end(p, stop);
    if (!it->end)
      goto bad;
    p = it->end + 1;
    if (!lookup(c, it->no))
      found++;
  }
  if (!num)
    goto bad;
  if (!read_lineup(c, data, end, items, num))
    note("lineup incomplete or inconsistent, preserving station visibility");
  for (int i = 0; i < c->n; i++) {
    Channel *ch = &c->row[i];
    char path[256] = {0}, epg[64], name[128];
    bool have = false;
    for (int j = 0; j < num; j++)
      if (!strcmp(items[j].no, ch->no)) {
        Item *x = &items[j];
        if (string_field(x->begin, x->end, platform.epg_key, epg, sizeof epg) &&
            key_ok(epg))
          strcpy(ch->epgid, epg);
        if (string_field(x->begin, x->end, platform.name_key, name,
                         sizeof name) &&
            !strpbrk(name, "\r\n\"") && strcmp(name, ch->name) &&
            !strstr(ch->alias, name)) {
          size_t k = strlen(ch->alias);
          if (k + strlen(name) + 2 <= sizeof ch->alias) {
            if (k)
              strcat(ch->alias, ";");
            strcat(ch->alias, name);
          }
        }
        have = picture(x->begin, x->end, path, sizeof path);
        break;
      }
    if (!have) {
      char peers[64];
      strcpy(peers, ch->alt);
      char *q = peers, *no;
      while (!have && (no = strsep(&q, "/")) && *no)
        for (int j = 0; j < num; j++)
          if (!strcmp(items[j].no, no)) {
            have = picture(items[j].begin, items[j].end, path, sizeof path);
            break;
          }
    }
    if (have && !assign_url(&ch->logo, path))
      goto bad;
  }
  free(items);
  return found;
bad:
  free(items);
  return -1;
}

int platform_catalog(Catalog *dest, const Catalog *feed, bool online) {
  dest->row = calloc(platform.count, sizeof(Channel));
  if (!dest->row)
    return -1;
  dest->capacity = (int)platform.count;
  for (size_t i = 0; i < platform.count; i++) {
    const Station *s = &platform.stations[i];
    Channel *ch = &dest->row[dest->n++];
#define COPY(field, key)                                                       \
  if (fmt(ch->field, sizeof ch->field, "%s", s->key) < 0)                      \
  return -1
    COPY(no, no);
    if (fmt(ch->id, sizeof ch->id, "%s", s->id ? s->id : s->display) < 0)
      return -1;
    strcpy(ch->number, numbers[i]);
    COPY(name, name);
    COPY(group, group);
    COPY(epgid, epg);
    COPY(alias, aliases);
    COPY(alt, alt_nos);
#undef COPY
    char live[96];
    if (fmt(live, sizeof live, "rtp://%s", s->multicast) < 0 ||
        !assign_url(&ch->live, live) || !assign_url(&ch->logo, s->picture))
      return -1;
    const Channel *match = lookup(feed, s->no);
    if (match && match->archive && !assign_url(&ch->archive, match->archive))
      return -1;
  }
  // These two services were withdrawn between platform versions 11833 and
  // 11979. Keep their metadata for a confirmed relisting, not their old feeds.
  Catalog *previous = catalog_acquire();
  dest->lineup_version = previous ? previous->lineup_version : 11979;
  for (int i = 0; i < dest->n; i++) {
    Channel *ch = &dest->row[i];
    ch->withdrawn = previous ? !lookup(previous, ch->no)
                             : !strcmp(ch->no, "438") || !strcmp(ch->no, "402");
  }
  catalog_release(previous);
  if (online) {
    unsigned char *data = NULL;
    size_t len;
    int fresh = -1;
    if (fetch_bytes(platform.index, &data, 1024 * 1024, &len) == 200)
      fresh = parse_index(dest, (char *)data, len);
    free(data);
    if (fresh >= 0) {
      pthread_mutex_lock(&mu);
      state.discovered = fresh;
      pthread_mutex_unlock(&mu);
    } else
      note("index unavailable, using built-in mappings");
  }
  // Compact before building lookup tables, preserving channel numbers and IDs.
  int keep = 0;
  for (int i = 0; i < dest->n; i++) {
    Channel *ch = &dest->row[i];
    if (ch->withdrawn) {
      free((void *)ch->live);
      free((void *)ch->archive);
      free((void *)ch->logo);
    } else {
      if (keep != i)
        dest->row[keep] = *ch;
      keep++;
    }
  }
  dest->n = keep;
  return 0;
}
