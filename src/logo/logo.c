#include "platform/platform.h"

typedef struct {
  unsigned refs;
  unsigned char *bytes;
} Payload;

// The cache and each in-flight response own one reference under lock.
static void release(Payload *data) {
  if (data && !--data->refs) {
    free(data->bytes);
    free(data);
  }
}
typedef struct Image {
  struct Image *next;
  char *key;
  Payload *data;
  size_t size;
  uint32_t crc;
  time_t refresh;
  uint64_t used;
} Image;
static Image images[PLATFORM_IMAGES], *buckets[PLATFORM_IMAGES];
static size_t total;
static uint64_t tick;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
// Download on existing request threads only. Equal keys always serialize.
static pthread_mutex_t *loader_for(const char *key) {
#ifdef __APPLE__
  static pthread_mutex_t lanes[] = {
      PTHREAD_MUTEX_INITIALIZER, PTHREAD_MUTEX_INITIALIZER,
      PTHREAD_MUTEX_INITIALIZER, PTHREAD_MUTEX_INITIALIZER};
  return &lanes[crc32(0, (const Bytef *)key, (uInt)strlen(key)) %
                (sizeof lanes / sizeof lanes[0])];
#else
  (void)key;
  static pthread_mutex_t loader = PTHREAD_MUTEX_INITIALIZER;
  return &loader;
#endif
}

static const char *image_type(const unsigned char *p, size_t n) {
  if (n >= 8 && !memcmp(p, "\x89PNG\r\n\x1a\n", 8))
    return "image/png";
  if (n > 3 && p[0] == 255 && p[1] == 216 && p[2] == 255)
    return "image/jpeg";
  return NULL;
}
static int upstream(char *out, size_t len, const Channel *ch) {
  if (!ch || !ch->logo)
    return -1;
  return fmt(out, len, "%s%s", builtin_mode() ? platform.picture : "",
             ch->logo);
}
int logo_address(char *out, size_t len, const char *host, const Channel *ch,
                 bool gated) {
  if (!ch || !ch->logo)
    return -1;
  if (!strcmp(cfg.logo_mode, "direct"))
    return upstream(out, len, ch);
  return fmt(out, len, "%s/logo/%s?v=1%s%s", host, ch->no,
             gated ? "&token=" : "", gated ? cfg.access_token : "");
}
// A link points either to a bucket head or the previous entry's next field.
static Image **image_link(const char *key) {
  unsigned hash = crc32(0, (const Bytef *)key, (uInt)strlen(key));
  Image **link = &buckets[hash % PLATFORM_IMAGES];
  while (*link && strcmp((*link)->key, key))
    link = &(*link)->next;
  return link;
}
static Image *find_image(const char *key) {
  return *image_link(key);
}
static void discard(Image *im) {
  if (!im || !im->key)
    return;
  *image_link(im->key) = im->next;
  total -= im->size;
  free(im->key);
  release(im->data);
  *im = (Image){0};
}
static Image *oldest(void) {
  Image *victim = &images[0];
  for (size_t i = 1; i < PLATFORM_IMAGES; i++)
    if (images[i].used < victim->used)
      victim = &images[i];
  return victim;
}
void logo_stats(Health *h) {
  Catalog *c = catalog_acquire();
  pthread_mutex_lock(&lock);
  h->logos = h->image_count = 0;
  h->image_bytes = (int)total;
  for (size_t j = 0; j < PLATFORM_IMAGES; j++)
    if (images[j].size)
      h->image_count++;
  bool direct = !strcmp(cfg.logo_mode, "direct");
  for (int i = 0; c && i < c->n; i++) {
    const char *key = c->row[i].logo;
    if (!key)
      continue;
    Image *im = direct ? NULL : find_image(key);
    if (direct || (im && im->size))
      h->logos++;
  }
  pthread_mutex_unlock(&lock);
  catalog_release(c);
}
// Cache hits never wait for a slow network read. A single loader coalesces
// simultaneous misses and bounds temporary image storage on small routers.
static bool serve_cached(int fd, const char *key, bool allow_stale,
                         const char *headers) {
  pthread_mutex_lock(&lock);
  Image *im = find_image(key);
  if (!im || ((!allow_stale || !im->size) && im->refresh <= time(NULL))) {
    pthread_mutex_unlock(&lock);
    return false;
  }
  im->used = ++tick;
  size_t n = im->size;
  char tag[40];
  fmt(tag, sizeof tag, "\"logo-%zx-%08x\"", n, (unsigned)im->crc);
  bool unchanged = n && matches_etag(headers, tag);
  Payload *data = unchanged ? NULL : im->data;
  if (data)
    data->refs++;
  pthread_mutex_unlock(&lock);
  if (!n)
    error_response(fd, 502);
  else if (unchanged)
    cached_response(fd, tag, NULL, NULL, n, write_all);
  else {
    cached_response(fd, tag, image_type(data->bytes, n), data->bytes, n,
                    write_all);
    pthread_mutex_lock(&lock);
    release(data);
    pthread_mutex_unlock(&lock);
  }
  return true;
}
static unsigned char *load_image(const Channel *ch, const char *url,
                                 size_t *uncached_size) {
  unsigned char *buf = NULL;
  size_t size = 0;
  // The official 984 PNG is 159,348 bytes. Keep a bounded single download.
  int code = fetch_bytes(url, &buf, 160 * 1024, &size);
  bool valid = code == 200 && image_type(buf, size);
  uint32_t crc = valid ? (uint32_t)crc32(0, buf, (uInt)size) : 0;
  pthread_mutex_lock(&lock);
  Image *im = find_image(ch->logo);
  // A valid image can exceed a small cache budget. Serve it once, without
  // evicting unrelated logos or holding the loader lock during socket I/O.
  if (valid && size > (size_t)cfg.logo_max_bytes) {
    discard(im);
    pthread_mutex_unlock(&lock);
    *uncached_size = size;
    return buf;
  }
  if (!valid && im) {
    im->refresh = time(NULL) + cfg.logo_retry;
    goto done;
  }
  char *key = strdup(ch->logo);
  if (!key)
    goto done;
  discard(im);
  while (total + (valid ? size : 0) > (size_t)cfg.logo_max_bytes) {
    Image *victim = NULL;
    for (size_t i = 0; i < PLATFORM_IMAGES; i++)
      if (images[i].size && (!victim || images[i].used < victim->used))
        victim = &images[i];
    if (!victim) {
      free(key);
      goto done;
    }
    discard(victim);
  }
  im = oldest();
  discard(im);
  im->key = key;
  *image_link(key) = im;
  im->used = ++tick;
  im->refresh = time(NULL) + (valid ? cfg.logo_ttl : cfg.logo_retry);
  if (valid) {
    im->data = malloc(sizeof *im->data);
    unsigned char *exact = im->data ? realloc(buf, size) : NULL;
    if (exact) {
      *im->data = (Payload){1, exact};
      buf = NULL;
      im->size = size;
      im->crc = crc;
      total += size;
    } else {
      free(im->data);
      im->data = NULL;
      discard(im);
    }
  }
done:
  pthread_mutex_unlock(&lock);
  free(buf);
  return NULL;
}
void logo_get(int fd, const char *no, const char *headers) {
  Catalog *c = catalog_acquire();
  const Channel *ch = lookup(c, no);
  char url[URL_CAP + 128];
  bool stale_ok = false;
#ifdef GW_ROUTER
  pthread_mutex_lock(&mu);
  stale_ok = state.active_uhd > 0;
  pthread_mutex_unlock(&mu);
#endif
  if (strcmp(cfg.logo_mode, "cache") || upstream(url, sizeof url, ch) < 0)
    error_response(fd, 404);
  else if (!serve_cached(fd, ch->logo, stale_ok, headers)) {
    pthread_mutex_t *loader = loader_for(ch->logo);
    pthread_mutex_lock(loader);
    pthread_mutex_lock(&lock);
    Image *im = find_image(ch->logo);
    bool miss = !im || im->refresh <= time(NULL);
    pthread_mutex_unlock(&lock);
    size_t size = 0;
    unsigned char *once = miss ? load_image(ch, url, &size) : NULL;
    pthread_mutex_unlock(loader);
    if (once) {
      response(fd, 200, image_type(once, size), once, size);
      free(once);
    } else if (!serve_cached(fd, ch->logo, true, headers))
      error_response(fd, 503);
  }
  catalog_release(c);
}
