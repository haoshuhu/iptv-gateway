#include "platform/platform.h"

typedef struct {
  char *key;
  unsigned char *bytes;
  size_t size;
  uint32_t crc;
  time_t refresh;
  uint64_t used;
} Image;
static Image images[PLATFORM_IMAGES];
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
static Image *find_image(const char *key) {
  for (size_t i = 0; i < PLATFORM_IMAGES; i++)
    if (images[i].key && !strcmp(images[i].key, key))
      return &images[i];
  return NULL;
}
static void discard(Image *im) {
  if (!im)
    return;
  total -= im->size;
  free(im->key);
  free(im->bytes);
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
  for (int i = 0; c && i < c->n; i++) {
    const char *key = c->row[i].logo;
    if (!key)
      continue;
    Image *im = find_image(key);
    if (!strcmp(cfg.logo_mode, "direct") || (im && im->size))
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
  unsigned char *copy = n && !unchanged ? malloc(n) : NULL;
  if (copy)
    memcpy(copy, im->bytes, n);
  pthread_mutex_unlock(&lock);
  if (unchanged || copy) {
    cached_response(fd, tag, copy ? image_type(copy, n) : NULL, copy, n);
    free(copy);
  } else
    error_response(fd, n ? 503 : 502);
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
  im->used = ++tick;
  im->refresh = time(NULL) + (valid ? cfg.logo_ttl : cfg.logo_retry);
  if (valid) {
    unsigned char *exact = realloc(buf, size);
    if (exact) {
      im->bytes = exact;
      buf = NULL;
      im->size = size;
      im->crc = crc;
      total += size;
    } else
      discard(im);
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
