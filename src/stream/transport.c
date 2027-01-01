#include "gateway/diagnostics.h"
#include "gw.h"
// Only the operator's feed and local catalogue supply upstream destinations.
typedef struct {
  FILE *fp;
  long long left;
  bool chunks, local;
#ifdef GW_HANDOFF
  bool direct;
#endif
  int viewer_plus_one;
  int64_t deadline;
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
    if (a->ai_family == AF_INET && bind_iptv_interface(fd)) {
      close(fd);
      fd = -1;
      continue;
    }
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
// The media worker withholds the HTTP header until it has stream data.
// Cancel the local upstream promptly when a channel change closes the viewer.
enum { VIEWER_GONE = -1, START_TIMEOUT = -2 };
static int wait_media(int media, int viewer, int64_t deadline) {
  struct pollfd fds[2] = {{media, POLLIN, 0}, {viewer, POLLIN, 0}};
  while (!stopping) {
    int64_t left = deadline - elapsed_ms();
    if (left <= 0)
      return START_TIMEOUT;
    int rc = poll(fds, 2, (int)left);
    if (!rc)
      return START_TIMEOUT;
    if (rc < 0) {
      if (errno == EINTR)
        continue;
      return 502;
    }
    if (fds[1].revents) {
      char c;
      if (recv(viewer, &c, 1, MSG_PEEK | MSG_DONTWAIT) <= 0)
        return VIEWER_GONE;
      // Ignore pipelined bytes on a connection that will close after this GET.
      fds[1].events = 0;
    }
    if (fds[0].revents)
      return 0;
  }
  return VIEWER_GONE;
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
      s->local = true;
    } else if (!strncmp(url, "http://", 7)) {
      s->local = false;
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
#ifdef __APPLE__
    if (s->local) {
      int bytes = 128 * 1024;
      (void)setsockopt(fd, SOL_SOCKET, SO_RCVBUF, &bytes, sizeof bytes);
    }
#endif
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
    if (s->local && s->viewer_plus_one) {
      int result = wait_media(fd, s->viewer_plus_one - 1, s->deadline);
      if (result) {
        close(fd);
        return result;
      }
    }
    FILE *fp = fdopen(fd, "rb");
    if (!fp) {
      close(fd);
      return 502;
    }
#if defined(__linux__) || defined(__APPLE__)
    // Both splice and Darwin read() must see the first byte after the header.
    if (s->local && setvbuf(fp, NULL, _IONBF, 0))
      s->local = false;
#endif
    int code = 0;
    if (!fgets(line, sizeof line, fp) ||
        sscanf(line, "HTTP/%*s %d", &code) != 1) {
      fclose(fp);
      return 502;
    }
    loc[0] = 0;
    s->left = -1;
#ifdef GW_HANDOFF
    s->direct = false;
#endif
    s->chunks = false;
    s->chunk_left = 0;
    bool complete = false;
    for (int i = 0; i < 120 && fgets(line, sizeof line, fp); i++) {
      if (!strcmp(line, "\r\n") || !strcmp(line, "\n")) {
        complete = true;
        break;
      }
#ifdef GW_HANDOFF
      if (s->local && !strcmp(line, "X-Gateway-Handoff: 1\r\n"))
        s->direct = true;
#endif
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
#ifdef __APPLE__
  // Do not hold a short media burst until the next batch fills fread().
  // Framed HTTP responses continue through the normal decoder below.
  if (s->local && !s->chunks && s->left < 0) {
    ssize_t n;
    do {
      n = read(fileno(s->fp), buf, cap);
    } while (n < 0 && errno == EINTR && !stopping);
    return n;
  }
#endif
  if (ferror(s->fp))
    return -1;
  if (feof(s->fp))
    return s->chunks || s->left > 0 ? -1 : 0;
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
    if (!s->chunk_left) {
      char terminator[2];
      if (ferror(s->fp) || feof(s->fp) || fread(terminator, 1, 2, s->fp) != 2 ||
          memcmp(terminator, "\r\n", 2))
        return -1;
    }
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
#ifdef __linux__
// Return false to continue with source_read. Never lose bytes already in the
// pipe.
static bool relay_local_splice(int out, int src) {
  int p[2];
  if (pipe2(p, O_CLOEXEC))
    return false;
  bool finished = true;
  while (!stopping) {
    ssize_t pending = splice(src, NULL, p[1], NULL, 65536, 0);
    if (pending < 0 && errno == EINTR)
      continue;
    if (pending <= 0) {
      finished = pending == 0 || errno == EAGAIN || errno == ETIMEDOUT;
      break;
    }
    while (pending > 0 && !stopping) {
      ssize_t n = splice(p[0], NULL, out, NULL, (size_t)pending, 0);
      if (n > 0) {
        pending -= n;
        continue;
      }
      if (n < 0 && errno == EINTR)
        continue;
      if (n < 0 && (errno == EINVAL || errno == ENOSYS || errno == EOPNOTSUPP ||
                    errno == EPERM)) {
        char buf[4096];
        while (pending > 0) {
          size_t len =
              (size_t)pending < sizeof buf ? (size_t)pending : sizeof buf;
          n = read(p[0], buf, len);
          if (n < 0 && errno == EINTR)
            continue;
          if (n <= 0 || write_all(out, buf, (size_t)n))
            goto done;
          pending -= n;
        }
        finished = false;
      }
      goto done;
    }
  }
done:
  close(p[0]);
  close(p[1]);
  return finished;
}
#endif

#ifdef GW_HANDOFF
// After first-TS validation offer the TCP socket and a private control pair.
// The worker closes the old stream and waits for A before its first TCP
// write. Until EOF we still forward *all* queued data, including on peers
// that ignore the offer. Never replay bytes after ownership changes.
static bool direct_stream(int media, int viewer, char *buf, size_t cap) {
  int pair[2];
  if (socketpair(AF_UNIX, SOCK_STREAM, 0, pair))
    return false;
  for (int i = 0; i < 2; i++)
    fcntl(pair[i], F_SETFD, FD_CLOEXEC);
  int fds[] = {viewer, pair[1]};
  union { struct cmsghdr align; char buf[CMSG_SPACE(sizeof fds)]; } ancillary = {0};
  struct iovec iov = {(void *)"V", 1};
  struct msghdr msg = {.msg_iov = &iov, .msg_iovlen = 1,
                       .msg_control = ancillary.buf, .msg_controllen = sizeof ancillary.buf};
  struct cmsghdr *h = CMSG_FIRSTHDR(&msg);
  h->cmsg_level = SOL_SOCKET;
  h->cmsg_type = SCM_RIGHTS;
  h->cmsg_len = CMSG_LEN(sizeof fds);
  memcpy(CMSG_DATA(h), fds, sizeof fds);
  ssize_t sent = sendmsg(media, &msg, 0);
  int control = pair[0];
  if (sent != 1) {
    note("media handoff unavailable, retaining relay");
    close(pair[1]);
    close(control);
    return false;
  }
  for (;;) {
    ssize_t n = read(media, buf, cap);
    if (n < 0 && errno == EINTR)
      continue;
    if (!n)
      break;
    if (n < 0 || stopping || write_all(viewer, buf, n)) {
      note("media handoff cancelled during drain");
      goto done;
    }
  }
  struct timeval timeout = {.tv_sec = 5};
  setsockopt(control, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof timeout);
  // Keep the sent endpoint open until the receiver confirms ownership.
  // Early close can produce EV_EOF on Darwin during concurrent transfers.
  char ack;
  if (write_all(control, "A", 1) || read(control, &ack, 1) != 1 || ack != 'D') {
    note("media handoff not acknowledged");
    goto done;
  }
#ifdef GW_TEST_FEED
  note("media handoff acknowledged");
#endif
  close(pair[1]);
  pair[1] = -1;
  uint64_t stats[4];
  while (!stopping) {
    ssize_t n = recv(control, stats, sizeof stats, MSG_WAITALL);
    if (n < 0 && errno == EINTR)
      continue;
    if (n != sizeof stats)
      break;
#if defined(__APPLE__) && !defined(GW_HEADLESS)
    play_direct(stats);
#endif
  }
done:
  if (pair[1] >= 0)
    close(pair[1]);
  close(control);
  return true;
}
#endif

int relay(int fd, const char *url) {
  bool multicast = !strncmp(url, "rtp://", 6);
  Source s = {0};
  int64_t start = elapsed_ms();
  int64_t end = start + cfg.timeout * 1000;
#ifdef GW_ROUTER
  const int grace = 2500;
#else
  const int grace = 1500;
#endif
  // Leave enough budget for one complete worker timeout on the second try.
  bool early = multicast && cfg.timeout * 1000 >= grace + 5500;
  s.viewer_plus_one = fd + 1;
  s.deadline = early ? start + grace : end;
  int code = open_source(url, &s);
  bool retried = false;
  int64_t attempt = start;
  if (early && code == START_TIMEOUT && !stopping) {
    // Allow the last subscriber to leave before reopening. Never join in
    // parallel, retry an immediate refusal, or replace a playing source.
    struct pollfd viewer = {fd, POLLIN, 0};
    if (poll(&viewer, 1, 80) == 0 && end - elapsed_ms() > 5000) {
      retried = true;
      play_event(PLAY_RETRY);
      attempt = elapsed_ms();
      s.deadline = end;
      code = open_source(url, &s);
    } else if (viewer.revents) {
      code = VIEWER_GONE;
    }
  }
  if (code == VIEWER_GONE) {
    play_event(PLAY_CANCELLED);
    return -1;
  }
  if (code == START_TIMEOUT ||
      (multicast && code == 503 && elapsed_ms() - attempt >= 4900)) {
    play_event(multicast ? PLAY_NO_DATA : PLAY_MEDIA_ERROR);
    code = 503;
  } else if (code != 200) {
    play_event(PLAY_MEDIA_ERROR);
  }
  if (code != 200) {
    error_response(fd, code == 503 ? 503 : 502);
    return -1;
  }
  static const char head[] =
      "HTTP/1.1 200 OK\r\nContent-Type: video/mp2t\r\nCache-Control: "
      "no-store\r\nConnection: close\r\n\r\n";
  const size_t prefix = sizeof head - 1;
#ifdef __APPLE__
  char buf[sizeof head - 1 + 65536];
  size_t initial = s.local && !s.chunks && s.left < 0 ? 65536 : 188;
#else
  char buf[sizeof head - 1 + 188 * 64];
  size_t initial = 188;
#endif
  ssize_t n = 0;
  while (n < 188) {
    ssize_t part = source_read(&s, buf + prefix + n, initial - n);
    if (part <= 0)
      break;
    n += part;
  }
  if (n < 188 || (unsigned char)buf[prefix] != 0x47) {
    play_event(PLAY_INVALID_TS);
    fclose(s.fp);
    error_response(fd, 502);
    return -1;
  }
  // Send the headers and first verified TS packet together, even on a WAN.
  memcpy(buf, head, prefix);
  if (!write_all(fd, buf, prefix + n)) {
    play_first(retried);
#ifdef GW_HANDOFF
    if (s.local && s.direct && !s.chunks && s.left < 0 &&
        direct_stream(fileno(s.fp), fd, buf, sizeof buf)) {
      fclose(s.fp);
      return 0;
    }
#endif
#ifdef __linux__
    if (s.local && !s.chunks && s.left < 0 &&
        relay_local_splice(fd, fileno(s.fp))) {
      fclose(s.fp);
      return 0;
    }
#endif
    while (!stopping && (n = source_read(&s, buf, sizeof buf - prefix)) > 0) {
#if defined(__APPLE__) && !defined(GW_HEADLESS)
      int64_t before = elapsed_ms();
#endif
      if (write_all(fd, buf, (size_t)n))
        break;
#if defined(__APPLE__) && !defined(GW_HEADLESS)
      play_write((size_t)n, before);
#endif
    }
  } else {
    play_event(PLAY_CANCELLED);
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
    if (!*out || *len == cap) {
      if (*out)
        cap = cap > limit / 2 ? limit : cap * 2;
      unsigned char *buf = realloc(*out, cap);
      if (!buf) {
        code = 503;
        break;
      }
      *out = buf;
    }
    ssize_t n = source_read(&s, *out + *len, cap - *len);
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
