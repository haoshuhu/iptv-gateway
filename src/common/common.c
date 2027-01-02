#include "gw.h"
#ifdef __APPLE__
#include <net/if.h>
#endif
Settings cfg;
Health state;
Catalog *catalog;
pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
volatile sig_atomic_t stopping;
int fmt(char *out, size_t n, const char *pattern, ...) {
  va_list ap;
  va_start(ap, pattern);
  int r = vsnprintf(out, n, pattern, ap);
  va_end(ap);
  if (r < 0 || (size_t)r >= n) {
    if (n)
      out[0] = 0;
    return -1;
  }
  return r;
}
char *trim(char *p) {
  while (isspace((unsigned char)*p))
    p++;
  char *end = p + strlen(p);
  while (end > p && isspace((unsigned char)end[-1]))
    *--end = 0;
  return p;
}
bool key_ok(const char *s) {
  if (!s || !*s)
    return false;
  for (; *s; s++)
    if (!isalnum((unsigned char)*s) && !strchr("-_.", *s))
      return false;
  return true;
}
void note(const char *event) {
  if (cfg.log_level)
    fprintf(stderr, "gateway: %s\n", event);
}
int write_all(int fd, const void *data, size_t len) {
  const char *p = data;
  while (len) {
    ssize_t w = write(fd, p, len);
    if (w < 0 && errno == EINTR)
      continue;
    if (w <= 0)
      return -1;
    p += w;
    len -= w;
  }
  return 0;
}
int response(int fd, int status, const char *mime, const void *body, size_t n) {
  char head[400];
  const char *msg = status == 200   ? "OK"
                    : status == 401 ? "Unauthorized"
                    : status == 403 ? "Forbidden"
                    : status == 404 ? "Not Found"
                    : status == 503 ? "Service Unavailable"
                    : status == 502 ? "Bad Gateway"
                                    : "Bad Request";
  int l = fmt(
      head, sizeof head,
      "HTTP/1.1 %d %s\r\nContent-Type: %s\r\nContent-Length: "
      "%zu\r\nCache-Control: private, no-store\r\nConnection: close\r\n\r\n",
      status, msg, mime, n);
  if (l < 0 || write_all(fd, head, l))
    return -1;
  return write_all(fd, body, n);
}
void error_response(int fd, int status) {
  char m[48];
  int l = fmt(m, sizeof m, "request failed (%d)\n", status);
  response(fd, status, "text/plain", m, l);
}
// Only operator IPv4 connections opt in. Never bind a viewer or a UNIX socket.
int bind_iptv_interface(int fd) {
#ifdef __APPLE__
  if (*cfg.iptv_interface) {
    unsigned idx = if_nametoindex(cfg.iptv_interface);
    if (!idx)
      return -1;
    return setsockopt(fd, IPPROTO_IP, IP_BOUND_IF, &idx, sizeof idx);
  }
#else
  (void)fd;
#endif
  return 0;
}
int socket_local(const char *path, bool server) {
  struct sockaddr_un a = {.sun_family = AF_UNIX};
  if (fmt(a.sun_path, sizeof a.sun_path, "%s", path) < 0)
    return -1;
  int fd = socket(AF_UNIX, SOCK_STREAM, 0);
  if (fd < 0)
    return -1;
  fcntl(fd, F_SETFD, FD_CLOEXEC);
  if (server) {
    struct stat st;
    if (!lstat(path, &st) && S_ISSOCK(st.st_mode) && st.st_uid == geteuid())
      unlink(path);
    if (!bind(fd, (struct sockaddr *)&a, sizeof a) && !listen(fd, 10))
      return fd;
  } else if (!connect(fd, (struct sockaddr *)&a, sizeof a))
    return fd;
  close(fd);
  return -1;
}

// GET uses weak comparison. Only inspect complete header lines, never the URL.
bool matches_etag(const char *headers, const char *etag) {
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
// NULL body means the authenticated viewer already has this representation.
void cached_response(int fd, const char *etag, const char *mime,
                     const void *body, size_t size,
                     int (*send_data)(int, const void *, size_t)) {
  char head[256];
  int n;
  if (body)
    n = fmt(head, sizeof head,
            "HTTP/1.1 200 OK\r\nContent-Type: %s\r\nContent-Length: %zu\r\n"
            "ETag: W/%s\r\nCache-Control: private, no-cache\r\n"
            "Connection: close\r\n\r\n", mime, size, etag);
  else
    n = fmt(head, sizeof head,
            "HTTP/1.1 304 Not Modified\r\nETag: W/%s\r\n"
            "Cache-Control: private, no-cache\r\nConnection: close\r\n\r\n",
            etag);
  if (n > 0 && !write_all(fd, head, n) && body)
    send_data(fd, body, size);
}
