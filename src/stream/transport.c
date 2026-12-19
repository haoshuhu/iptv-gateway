#include "gw.h"
// Only the operator's feed and local catalogue supply upstream destinations.
typedef struct {
  FILE *fp;
  long long left;
  bool chunks;
  size_t chunk_left;
} Source;
static int dial(const char *host, const char *port) {
  struct addrinfo hints = {.ai_socktype = SOCK_STREAM}, *list;
  if (getaddrinfo(host, port, &hints, &list))
    return -1;
  int fd = -1;
  for (struct addrinfo *a = list; a; a = a->ai_next) {
    fd = socket(a->ai_family, SOCK_STREAM, 0);
    if (fd < 0)
      continue;
    fcntl(fd, F_SETFD, FD_CLOEXEC);
    int fl = fcntl(fd, F_GETFL);
    fcntl(fd, F_SETFL, fl | O_NONBLOCK);
    int rc = connect(fd, a->ai_addr, a->ai_addrlen);
    if (rc < 0 && errno == EINPROGRESS) {
      struct pollfd p = {fd, POLLOUT, 0};
      int err = 0;
      socklen_t n = sizeof err;
      if (poll(&p, 1, cfg.timeout * 1000) > 0 &&
          !getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &n) && !err)
        rc = 0;
    }
    if (!rc) {
      fcntl(fd, F_SETFL, fl);
      break;
    }
    close(fd);
    fd = -1;
  }
  freeaddrinfo(list);
  return fd;
}
static int open_source(const char *input, Source *s) {
  char url[4096], line[8192], loc[4096];
  if (fmt(url, sizeof url, "%s", input) < 0)
    return 400;
  s->left = -1;
  for (int hops = 0; hops <= 5; hops++) {
    if (strpbrk(url, " \r\n\t"))
      return 400;
    int fd = -1;
    char target[4608], auth[320] = "localhost";
    if (!strncmp(url, "rtp://", 6) || !strncmp(url, "rtsp://", 7) ||
        !strncmp(url, "udp://", 6)) {
      bool rtsp = url[2] == 's';
      const char *dest = strstr(url, "://") + 3;
      if (*dest == '@')
        dest++;
      if (fmt(target, sizeof target, "/%s/%s", rtsp ? "rtsp" : "rtp", dest) < 0)
        return 400;
      fd = socket_local(cfg.socket, false);
    } else if (!strncmp(url, "http://", 7)) {
      char *start = url + 7, *path = strchr(start, '/');
      if (!path || path - start > 300 || path == start)
        return 400;
      fmt(auth, sizeof auth, "%.*s", (int)(path - start), start);
      if (strchr(auth, '@') || fmt(target, sizeof target, "%s", path) < 0)
        return 400;
      char name[320];
      strcpy(name, auth);
      char *h = name, *p = NULL;
      if (*h == '[') {
        h++;
        char *end = strchr(h, ']');
        if (!end)
          return 400;
        *end++ = 0;
        if (*end == ':')
          p = end + 1;
        else if (*end)
          return 400;
      } else {
        p = strchr(h, ':');
        if (p)
          *p++ = 0;
      }
      if (p && (!*p || strspn(p, "0123456789") != strlen(p)))
        return 400;
      fd = dial(h, p ? p : "80");
    } else
      return 400;
    if (fd < 0)
      return 502;
    struct timeval tv = {cfg.timeout, 0};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
    int n = fmt(line, sizeof line,
                "GET %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: "
                "IPTV-Gateway/1\r\nConnection: close\r\n\r\n",
                target, auth);
    if (n < 0 || write_all(fd, line, n)) {
      close(fd);
      return 502;
    }
    FILE *fp = fdopen(fd, "rb");
    if (!fp) {
      close(fd);
      return 502;
    }
    int code = 0;
    if (!fgets(line, sizeof line, fp) ||
        sscanf(line, "HTTP/%*s %d", &code) != 1) {
      fclose(fp);
      return 502;
    }
    loc[0] = 0;
    s->left = -1;
    s->chunks = false;
    s->chunk_left = 0;
    bool complete = false;
    for (int i = 0; i < 120 && fgets(line, sizeof line, fp); i++) {
      if (!strcmp(line, "\r\n") || !strcmp(line, "\n")) {
        complete = true;
        break;
      }
      if (!strncasecmp(line, "Location:", 9))
        fmt(loc, sizeof loc, "%s", trim(line + 9));
      if (!strncasecmp(line, "Content-Length:", 15))
        s->left = strtoll(line + 15, NULL, 10);
      if (!strncasecmp(line, "Transfer-Encoding:", 18) &&
          !strcasecmp(trim(line + 18), "chunked"))
        s->chunks = true;
    }
    if (!complete) {
      fclose(fp);
      return 502;
    }
    if (code == 200) {
      s->fp = fp;
      return 200;
    }
    fclose(fp);
    if (code < 300 || code >= 400 || !*loc)
      return code ? code : 502;
    if (*loc == '/') {
      if (fmt(url, sizeof url, "http://%s%s", auth, loc) < 0)
        return 502;
    } else if (!strncmp(loc, "http://", 7))
      strcpy(url, loc);
    else
      return 502;
  }
  return 502;
}
static ssize_t source_read(Source *s, void *buf, size_t cap) {
  if (s->chunks) {
    if (!s->chunk_left) {
      char line[128], *end;
      if (!fgets(line, sizeof line, s->fp))
        return -1;
      s->chunk_left = strtoul(line, &end, 16);
      if (end == line)
        return -1;
      if (!s->chunk_left)
        return 0;
    }
    if (cap > s->chunk_left)
      cap = s->chunk_left;
  } else if (s->left >= 0 && s->left < (long long)cap)
    cap = (size_t)s->left;
  if (!cap)
    return 0;
  size_t n = fread(buf, 1, cap, s->fp);
  if (!n)
    return ferror(s->fp) || s->chunks || s->left > 0 ? -1 : 0;
  if (s->chunks) {
    s->chunk_left -= n;
    if (!s->chunk_left && (fgetc(s->fp) != '\r' || fgetc(s->fp) != '\n'))
      return -1;
  } else if (s->left >= 0)
    s->left -= n;
  return (ssize_t)n;
}
int fetch(const char *url, void *out, size_t cap, size_t *len) {
  *len = 0;
  Source s = {.left = -1};
  if (url[0] == '/') {
    s.fp = fopen(url, "rb");
    if (!s.fp)
      return 404;
  } else {
    int code = open_source(url, &s);
    if (code != 200)
      return code;
  }
  int result = 200;
  for (;;) {
    size_t space = cap - *len;
    if (!space) {
      result = 413;
      break;
    }
    ssize_t n =
        source_read(&s, (char *)out + *len, space < 32768 ? space : 32768);
    if (n <= 0) {
      if (n < 0)
        result = 502;
      break;
    }
    *len += n;
  }
  fclose(s.fp);
  return result;
}
/*
 * Fast path for a local rtp2httpd source (rtp:// or rtsp://).
 *
 * The generic relay below parses an HTTP response with stdio, copies every
 * payload byte into this process, and writes it again to the player.  For a
 * 4K feed that is an expensive extra hop on a single-core router.  rtp2httpd's
 * streaming response is close-delimited (no Content-Length/chunked), so after
 * validating the HTTP header and the first 188-byte TS packet we can splice
 * the rest from the Unix socket to the client socket without copying it
 * through user space.  Any response that is not 200 (or a failed request)
 * follows the same error mapping as the generic path.
 */
static int relay_local_splice(int out, const char *url) {
  bool rtsp = !strncmp(url, "rtsp://", 7);
  const char *dest = strstr(url, "://") + 3;
  if (*dest == '@')
    dest++;
  char target[4608], request[5000];
  if (fmt(target, sizeof target, "/%s/%s", rtsp ? "rtsp" : "rtp", dest) < 0) {
    error_response(out, 400);
    return -1;
  }
  int src = socket_local(cfg.socket, false);
  if (src < 0) {
    error_response(out, 502);
    return -1;
  }
  struct timeval tv = {cfg.timeout, 0};
  setsockopt(src, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
  setsockopt(src, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
  int n = fmt(request, sizeof request,
              "GET %s HTTP/1.1\r\nHost: localhost\r\nUser-Agent: "
              "IPTV-Gateway/1\r\nConnection: close\r\n\r\n",
              target);
  if (n < 0 || write_all(src, request, (size_t)n)) {
    close(src);
    error_response(out, 502);
    return -1;
  }

  /* Read exactly the response header (byte-at-a-time so no body is consumed
   * into a stdio buffer).  rtp2httpd responses are small fixed HTTP headers. */
  char head[2048];
  size_t hn = 0;
  bool header_done = false;
  while (hn < sizeof head - 1) {
    char c;
    ssize_t r = recv(src, &c, 1, 0);
    if (r == 1) {
      head[hn++] = c;
      if (hn >= 4 && !memcmp(head + hn - 4, "\r\n\r\n", 4)) {
        header_done = true;
        break;
      }
    } else if (r < 0 && errno == EINTR) {
      continue;
    } else {
      break;
    }
  }
  if (!header_done) {
    close(src);
    error_response(out, 502);
    return -1;
  }
  head[hn] = 0;
  int code = 0;
  if (sscanf(head, "HTTP/%*s %d", &code) != 1)
    code = 0;
  if (code != 200) {
    close(src);
    error_response(out, code == 503 ? 503 : 502);
    return -1;
  }

  char first[188];
  size_t got = 0;
  while (got < sizeof first) {
    ssize_t r = recv(src, first + got, sizeof first - got, 0);
    if (r > 0) {
      got += (size_t)r;
    } else if (r < 0 && errno == EINTR) {
      continue;
    } else {
      break;
    }
  }
  if (got != sizeof first || (unsigned char)first[0] != 0x47) {
    close(src);
    error_response(out, 502);
    return -1;
  }
  static const char reply[] =
      "HTTP/1.1 200 OK\r\nContent-Type: video/mp2t\r\nCache-Control: "
      "no-store\r\nConnection: close\r\n\r\n";
  if (write_all(out, reply, sizeof reply - 1) ||
      write_all(out, first, sizeof first)) {
    close(src);
    return -1;
  }

  int p[2];
  if (pipe(p)) {
    close(src);
    return -1;
  }
  fcntl(p[0], F_SETFD, FD_CLOEXEC);
  fcntl(p[1], F_SETFD, FD_CLOEXEC);
  for (;;) {
    if (stopping)
      break;
    ssize_t moved = splice(src, NULL, p[1], NULL, 65536, SPLICE_F_MOVE);
    if (moved > 0) {
      while (moved > 0) {
        ssize_t w = splice(p[0], NULL, out, NULL, (size_t)moved, SPLICE_F_MOVE);
        if (w > 0) {
          moved -= w;
        } else if (w < 0 && errno == EINTR) {
          continue;
        } else {
          goto done;
        }
      }
    } else if (moved < 0 && errno == EINTR) {
      continue;
    } else {
      break;
    }
  }
done:
  close(p[0]);
  close(p[1]);
  close(src);
  return 0;
}

int relay(int fd, const char *url) {
  if (!strncmp(url, "rtp://", 6) || !strncmp(url, "rtsp://", 7))
    return relay_local_splice(fd, url);
  Source s = {0};
  int code = open_source(url, &s);
  if (code != 200) {
    error_response(fd, code == 503 ? 503 : 502);
    return -1;
  }
  char buf[188 * 64];
  ssize_t n = 0;
  while (n < 188) {
    ssize_t part = source_read(&s, buf + n, 188 - n);
    if (part <= 0)
      break;
    n += part;
  }
  if (n != 188 || (unsigned char)buf[0] != 0x47) {
    fclose(s.fp);
    error_response(fd, 502);
    return -1;
  }
  const char *head =
      "HTTP/1.1 200 OK\r\nContent-Type: video/mp2t\r\nCache-Control: "
      "no-store\r\nConnection: close\r\n\r\n";
  if (!write_all(fd, head, strlen(head))) {
    do {
      if (write_all(fd, buf, n))
        break;
      n = source_read(&s, buf, sizeof buf);
    } while (n > 0 && !stopping);
  }
  fclose(s.fp);
  return 0;
}
// Dynamic network buffers grow only when necessary. The caller owns *out.
int fetch_bytes(const char *url, unsigned char **out, size_t limit,
                size_t *len) {
  *len = 0;
  *out = NULL;
  Source s = {.left = -1};
  int code = open_source(url, &s);
  if (code != 200)
    return code;
  if (s.left > (long long)limit) {
    fclose(s.fp);
    return 413;
  }
  size_t cap = s.left > 0 ? (size_t)s.left : 8192;
  if (cap > limit)
    cap = limit;
  for (;;) {
    if (*len == limit) {
      char tail;
      code = source_read(&s, &tail, 1) == 0 ? 200 : 413;
      break;
    }
    if (*len == cap)
      cap = cap * 2 > limit ? limit : cap * 2;
    unsigned char *buf = realloc(*out, cap);
    if (!buf) {
      code = 503;
      break;
    }
    *out = buf;
    ssize_t n = source_read(&s, buf + *len, cap - *len);
    if (n <= 0) {
      code = n < 0 ? 502 : 200;
      break;
    }
    *len += (size_t)n;
    if (!s.chunks && s.left == 0)
      break;
  }
  fclose(s.fp);
  return code;
}
static int download(const char *url, const char *path, time_t deadline,
                    size_t limit) {
  Source s = {.left = -1};
  if (url[0] == '/') {
    s.fp = fopen(url, "rb");
    if (!s.fp)
      return -1;
  } else {
    int status = open_source(url, &s);
    if (status != 200)
      return status;
  }
  int out = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW, 0600);
  if (out < 0) {
    fclose(s.fp);
    return -1;
  }
  int rc = -1;
  char buf[32768];
  size_t total = 0;
  while (!stopping && time(NULL) < deadline) {
    ssize_t n = source_read(&s, buf, sizeof buf);
    if (n <= 0) {
      if (!n)
        rc = 0;
      break;
    }
    total += n;
    if (total > limit || write_all(out, buf, n))
      break;
  }
  if (close(out))
    rc = -1;
  fclose(s.fp);
  return rc ? 502 : 200;
}

int save_feed(const char *url, const char *path) {
  int status =
      download(url, path, time(NULL) + cfg.timeout * 4, 2U * 1024 * 1024 - 1);
  return status < 0 ? 502 : status;
}
int save_source(const char *url, const char *path, time_t deadline) {
#ifdef GW_ROUTER
  size_t limit = 2U * 1024 * 1024;
#else
  size_t limit = 64U * 1024 * 1024;
#endif
  return download(url, path, deadline, limit) == 200 ? 0 : -1;
}
