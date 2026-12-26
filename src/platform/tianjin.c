#include "epg/parser.h"
#include "platform.h"

// Only shared Tianjin Unicom metadata goes here. Never store individual
// profiles.
#define ORIGIN "http://10.3.6.14:4000"
static const Station stations[] = {
#include "stations.inc"
};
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
// Verified media paths, independent of the RTSP server address and session.
const char *platform_replay_path(const char *no) {
  if (!strcmp(no, "306"))
    return "/live/ch15050711224496814429.mpg";
  return NULL;
}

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
          !strcmp(item, "000") || (len == 4 && item[0] == '0'))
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
// Only apply a complete index. A malformed refresh keeps the compiled mapping.
int parse_index(Catalog *c, const char *data, size_t len) {
  const char *end = data + len, *p = json_value(data, end, platform.collection);
  if (!p || *p != '{')
    return -1;
  const char *stop = json_object_end(p, end);
  if (!stop)
    return -1;
  typedef struct {
    char no[16];
    const char *begin, *end;
  } Item;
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
  return 0;
}
