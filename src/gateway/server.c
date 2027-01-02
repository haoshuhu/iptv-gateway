#include "archive/auth.h"
#include "archive/catchup.h"
#include "gateway/diagnostics.h"
#include "gw.h"
typedef struct {
  int fd;
  bool v6;
  uint32_t ip;
} Client;
static int connections;
static int diagnostics_port;
// Availability of an advertised entry does not establish playback rights.
static const char *source_archive_status(const Health *h) {
#ifndef GW_TEST_FEED
  (void)h;
  return operator_archive_status();
#else
  if (!*cfg.playlist)
    return operator_archive_status();
  if (h->source_fail == 401 || h->source_fail == 403)
    return "rejected";
  if (h->source_fail)
    return "source_error";
  if (!h->synced)
    return "pending";
  return h->catchup ? "listed" : "unmatched";
#endif
}
static void health(int fd, bool http) {
  pthread_mutex_lock(&mu);
  Health h = state;
  GuideReport report = guide_report;
  pthread_mutex_unlock(&mu);
  auth_health(&h);
  logo_stats(&h);
  {
    Catalog *list = catalog_acquire();
    bool flags[MAX_ROWS];
    h.catchup = archive_flags(list, flags);
    catalog_release(list);
  }
  char b[1880], host[320], local[704] = "";
  if (!http) {
    // The platform's text is private to the local control socket and dashboard.
    char message[2 * sizeof h.auth_error_tip], *out = message;
    for (const char *p = auth_error_message(&h); *p; p++) {
      if (*p == '"' || *p == '\\')
        *out++ = '\\';
      *out++ = *p;
    }
    *out = 0;
    char url[64] = "";
#ifndef GW_HEADLESS
    if (diagnostics_port)
      fmt(url, sizeof url, "http://127.0.0.1:%d/diagnostics", diagnostics_port);
#endif
    fmt(local, sizeof local,
        ",\"auth_error_code\":\"%s\",\"auth_error_message\":\"%s\","
        "\"diagnostics_url\":\"%s\"", h.auth_error_code, message, url);
  }
  time_t now = time(NULL);
  int n = fmt(
      b, sizeof b,
      "{\"ok\":%s,\"channels\":%d,\"catchup\":%d,\"logo_ready\":%d,\"image_"
      "count\":%d,\"image_bytes\":%d,\"epg_"
      "chans\":%d,\"epg_progs\":%d,"
      "\"new_channels\":%d,\"active\":%d,\"media_up\":%d,\"source_error\":%"
      "d,\"epg_fail\":%d,"
      "\"refreshing\":%d,\"epg_busy\":%d,\"source_age\":%ld,\"epg_age\":%"
      "ld,\"uptime\":%ld,\"v6_ready\":%s,\"archive_status\":\"%s\","
      "\"auth\":\"%s\",\"auth_ready\":%s,\"auth_age\":%d,\"epg_heartbeats\":%d,"
      "\"epg_missing\":%d,\"epg_future_empty\":%d,\"epg_reused\":%d,"
      "\"epg_fallback\":%d,\"epg_requests\":%d,\"epg_retries\":%d%s}\n",
      h.channels && h.media_up && h.programmes && h.auth_ready ? "true"
                                                               : "false",
      h.channels, h.catchup, h.logos, h.image_count, h.image_bytes,
      h.epg_channels, h.programmes, h.discovered, h.active, h.media_up,
      h.source_fail, h.epg_fail, h.source_busy, h.epg_busy,
      h.synced ? (long)(now - h.synced) : -1L,
      h.epg_at ? (long)(now - h.epg_at) : -1L, (long)(now - h.started),
      h.v6_listening && origin(true, playback_access(true, 0), host, sizeof host) >= 0 ? "true" : "false",
      source_archive_status(&h), auth_state_name(h.auth_state),
      h.auth_ready ? "true" : "false",
      h.auth_since ? (int)(now - h.auth_since) : -1, h.auth_checks,
      report.missing, report.future, report.reused, report.fallback,
      report.requests, report.retries, local);
  if (http)
    response(fd, 200, "application/json", b, n);
  else
    write_all(fd, b, n);
}
static bool diagnostic_host(const char *headers, bool loopback) {
  const char *end = strstr(headers, "\r\n\r\n");
  const char *host = strcasestr(headers, "\r\nHost:");
  if (!end || !host || host >= end)
    return false;
  host += 7;
  const char *again = strcasestr(host, "\r\nHost:");
  if (again && again < end)
    return false;
  host += strspn(host, " \t");
  if (loopback) {
    if (strncmp(host, "127.0.0.1", 9) && strncasecmp(host, "localhost", 9))
      return false;
    host += 9;
  } else {
    size_t n = strlen(cfg.host4);
    if (strncmp(host, cfg.host4, n))
      return false;
    host += n;
  }
  if (*host == ':') {
    host++;
    size_t digits = strspn(host, "0123456789");
    if (!digits || digits > 5 || (!loopback && atoi(host) != cfg.port4))
      return false;
    host += digits;
  } else if (!loopback && cfg.port4 != 80)
    return false;
  return !strncmp(host, "\r\n", 2);
}

bool diagnostics_allowed(bool v6, uint32_t peer, const char *headers,
                         bool temporary) {
  if (v6 || !strcmp(cfg.diagnostics, "off"))
    return false;
  if (peer == INADDR_LOOPBACK)
    return diagnostic_host(headers, true);
  return !temporary && !strcmp(cfg.diagnostics, "lan") &&
         (peer & cfg.mask) == cfg.network && diagnostic_host(headers, false);
}

static void handle(int fd, bool v6, uint32_t peer, bool diagnostics_only) {
  char buf[8192];
  size_t used = 0;
  while (used < sizeof buf - 1) {
    ssize_t n = read(fd, buf + used, sizeof buf - 1 - used);
    if (n <= 0)
      return;
    used += n;
    buf[used] = 0;
    if (strstr(buf, "\r\n\r\n"))
      break;
  }
  if (!strstr(buf, "\r\n\r\n") || strncmp(buf, "GET /", 5)) {
    error_response(fd, 400);
    return;
  }
  char *path = buf + 4, *space = strchr(path, ' ');
  if (!space) {
    error_response(fd, 400);
    return;
  }
  *space = 0;
  char *q = strchr(path, '?');
  if (q)
    *q++ = 0;
  else
    q = "";
  if (!strcmp(path, "/diagnostics")) {
    if (diagnostics_allowed(v6, peer, space + 1, diagnostics_only))
      dashboard(fd);
    else
      error_response(fd, !strcmp(cfg.diagnostics, "off") ? 404 : 403);
    return;
  }
  if (diagnostics_only) {
    error_response(fd, 403);
    return;
  }
  bool only6 = !strcmp(path, "/tv6") || !strcmp(path, "/playlist-v6.m3u");
  Access incoming = playback_access(v6, peer);
  Access access = only6 ? playback_access(true, 0) : incoming;
  if (incoming == DENIED) {
    error_response(fd, 403);
    return;
  }
  if ((incoming == TOKEN || access == TOKEN) && !valid_token(q)) {
    error_response(fd, 401);
    return;
  }
  if (!strcmp(path, "/") || !strcmp(path, "/health") ||
      !strcmp(path, "/status"))
    health(fd, true);
  else if (!strcmp(path, "/playlist.m3u") ||
           !strcmp(path, "/playlist-v4.m3u") ||
           !strcmp(path, "/playlist-v6.m3u"))
    playlist_get(fd, v6 || only6, access);
  else if (!strcmp(path, "/epgiptv.gz") || !strcmp(path, "/epgiptv.xml.gz"))
    guide_get(fd, true, v6, access, space + 1);
  else if (!strcmp(path, "/epgiptv.xml"))
    guide_get(fd, false, v6, access, NULL);
  else if (!strncmp(path, "/logo/", 6)) {
    char *no = path + 6;
    char *dot = strrchr(no, '.');
    if (dot && (!strcmp(dot, ".png") || !strcmp(dot, ".jpg")))
      *dot = 0;
    if (!key_ok(no) || strlen(no) >= 16)
      error_response(fd, 404);
    else
      logo_get(fd, no, space + 1);
  } else if (!strcmp(path, "/tv") || !strcmp(path, "/tv6")) {
    char no[16], url[URL_CAP + 100];
    if (!query(q, "ch", no, sizeof no)) {
      error_response(fd, 400);
      return;
    }
    Catalog *list = catalog_acquire();
    const Channel *ch = lookup(list, no);
    if (!ch) {
      catalog_release(list);
      error_response(fd, 404);
      return;
    }
    // Reserve capacity before requesting a fresh replay URL from the platform.
    bool uhd = strcasestr(ch->name, "4K") || strcasestr(ch->name, "8K") ||
               strcasestr(ch->name, "UHD");
    char begin[32];
    bool replay = !ch->live || query(q, "b", begin, sizeof begin);
    play_start(no, v6, replay);
    pthread_mutex_lock(&mu);
    bool uhd_full =
        uhd && cfg.uhd_clients && state.active_uhd >= cfg.uhd_clients;
    bool full = state.active >= cfg.clients || uhd_full;
    if (!full) {
      state.active++;
      if (uhd)
        state.active_uhd++;
    }
    pthread_mutex_unlock(&mu);
    if (full) {
      play_event(uhd_full ? PLAY_UHD_FULL : PLAY_CLIENT_FULL);
      play_end();
      catalog_release(list);
      error_response(fd, 503);
      return;
    }
    int code = stream_url(ch, q, url, sizeof url, time(NULL));
    catalog_release(list);
    if (code == 200)
      relay(fd, url);
    else {
      play_event(code == 400     ? PLAY_BAD_REQUEST
                 : !auth_ready() ? PLAY_AUTH_WAIT
                                 : PLAY_REPLAY_ERROR);
      error_response(fd, code);
    }
    play_end();
    pthread_mutex_lock(&mu);
    state.active--;
    if (uhd)
      state.active_uhd--;
    pthread_mutex_unlock(&mu);
  } else
    error_response(fd, 404);
}
#ifdef GW_POOL
// Hand work only to threads already waiting. Long-lived streams cannot
// occupy a fixed pool and starve status, playlist or control requests.
enum { SPARES = 4 };
static Client pending[SPARES];
static int waiting, queued, next_client;
static pthread_cond_t work = PTHREAD_COND_INITIALIZER;
#endif

static void *client_thread(void *arg) {
  Client c = *(Client *)arg;
  free(arg);
  for (;;) {
    handle(c.fd, c.v6, c.ip, false);
    close(c.fd);
    pthread_mutex_lock(&mu);
    connections--;
#ifdef GW_POOL
    if (!stopping && waiting < SPARES) {
      struct timespec until;
      clock_gettime(CLOCK_REALTIME, &until);
      until.tv_sec += 30;
      waiting++;
      while (!queued && !stopping)
        if (pthread_cond_timedwait(&work, &mu, &until))
          break;
      waiting--;
      if (queued) {
        c = pending[next_client];
        next_client = (next_client + 1) % SPARES;
        queued--;
        pthread_mutex_unlock(&mu);
        continue;
      }
    }
#endif
    pthread_mutex_unlock(&mu);
    return NULL;
  }
}

static void dispatch(Client client, const pthread_attr_t *attr) {
  pthread_mutex_lock(&mu);
  if (connections >= cfg.clients + cfg.aux_clients) {
    pthread_mutex_unlock(&mu);
    play_event(PLAY_HTTP_FULL);
    error_response(client.fd, 503);
    close(client.fd);
    return;
  }
  connections++;
#ifdef GW_POOL
  if (queued < waiting) {
    pending[(next_client + queued++) % SPARES] = client;
    pthread_cond_signal(&work);
    pthread_mutex_unlock(&mu);
    return;
  }
#endif
  pthread_mutex_unlock(&mu);
  Client *c = malloc(sizeof *c);
  pthread_t th;
  if (c) {
    *c = client;
    if (!pthread_create(&th, attr, client_thread, c))
      return;
    free(c);
  }
  close(client.fd);
  pthread_mutex_lock(&mu);
  connections--;
  pthread_mutex_unlock(&mu);
}
static int listener(bool six, bool diagnostics_only) {
#ifdef GW_TEST_AUTH
  if (six && getenv("GW_TEST_NO_IPV6"))
    return -1;
#endif
  int fd = socket(six ? AF_INET6 : AF_INET, SOCK_STREAM, 0);
  if (fd < 0)
    return -1;
  fcntl(fd, F_SETFD, FD_CLOEXEC);
  int one = 1, rc;
  setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
  if (six) {
    struct sockaddr_in6 a = {.sin6_family = AF_INET6,
                             .sin6_port = htons(cfg.port6)};
    if (!strcmp(cfg.host6, "::1"))
      a.sin6_addr = in6addr_loopback;
    if (setsockopt(fd, IPPROTO_IPV6, IPV6_V6ONLY, &one, sizeof one)) {
      close(fd);
      return -1;
    }
    rc = bind(fd, (struct sockaddr *)&a, sizeof a);
  } else {
    struct sockaddr_in a = {.sin_family = AF_INET,
                            .sin_port = htons(diagnostics_only ? 0 : cfg.port4)};
    if (diagnostics_only || !strncmp(cfg.host4, "127.", 4))
      a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    rc = bind(fd, (struct sockaddr *)&a, sizeof a);
    if (!rc && diagnostics_only) {
      socklen_t len = sizeof a;
      rc = getsockname(fd, (struct sockaddr *)&a, &len);
      if (!rc && (ntohs(a.sin_port) == cfg.port4 || ntohs(a.sin_port) == cfg.port6))
        rc = -1;
      if (!rc)
        diagnostics_port = ntohs(a.sin_port);
    }
  }
  if (rc || listen(fd, 128)) {
    close(fd);
    return -1;
  }
  return fd;
}
static void control(int fd) {
  char cmd[48];
  ssize_t n = read(fd, cmd, sizeof cmd - 1);
  if (n <= 0)
    return;
  cmd[n] = 0;
  if (!strcmp(cmd, "status"))
    health(fd, false);
  else if (!strcmp(cmd, "refresh")) {
    request_refresh();
    write_all(fd, "queued\n", 7);
  } else if (!strcmp(cmd, "stop")) {
    stopping = 1;
    write_all(fd, "stopping\n", 9);
  }
}
int control_request(const char *cmd) {
  int fd = socket_local(cfg.control, false);
  if (fd < 0)
    return -1;
  if (write_all(fd, cmd, strlen(cmd))) {
    close(fd);
    return -1;
  }
  shutdown(fd, SHUT_WR);
  char buf[2048];
  ssize_t n = read(fd, buf, sizeof buf);
  if (n > 0)
    write_all(STDOUT_FILENO, buf, n);
  close(fd);
  // The control socket disappears before the scheduler and worker exit.
  // Do not report a successful stop until a new process can own the lock.
  if (n > 0 && !strcmp(cmd, "stop")) {
    char path[PATH_CAP];
    if (fmt(path, sizeof path, "%s/lock", cfg.runtime) < 0)
      return -1;
    int lf = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (lf < 0)
      return -1;
    for (int i = 0; i < 300; ++i) {
      if (flock(lf, LOCK_EX | LOCK_NB) == 0) {
        close(lf);
        return 0;
      }
      if (errno != EWOULDBLOCK && errno != EINTR)
        break;
      usleep(100000);
    }
    close(lf);
    return -1;
  }
  return n > 0 ? 0 : -1;
}
static int wait_for_auth(int control_fd) {
  // Keep both player ports closed until login succeeds. Only local status
  // reports the temporary loopback address for the diagnostics page.
#ifdef GW_HEADLESS
  int diag = -1;
#else
  int diag = !strcmp(cfg.diagnostics, "off") ? -1 : listener(false, true);
#endif
  struct pollfd p[] = {{control_fd, POLLIN, 0}, {diag, POLLIN, 0}};
  int result = 0;
  while (!stopping && !auth_ready()) {
    int rc = poll(p, 2, 400);
    if (rc < 0 && errno != EINTR) {
      result = -1;
      break;
    }
    if (rc <= 0)
      continue;
    if (p[0].revents & POLLIN) {
      int fd = accept(control_fd, NULL, NULL);
      if (fd >= 0) {
        control(fd);
        close(fd);
      }
    }
    if (p[1].revents & POLLIN) {
      int fd = accept(diag, NULL, NULL);
      if (fd >= 0) {
        struct timeval timeout = {.tv_sec = 1};
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof timeout);
        setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof timeout);
        handle(fd, false, INADDR_LOOPBACK, true);
        close(fd);
      }
    }
  }
  if (diag >= 0)
    close(diag);
  diagnostics_port = 0;
  return stopping ? -1 : result;
}

int serve(void) {
  char lock[PATH_CAP];
  fmt(lock, sizeof lock, "%s/lock", cfg.runtime);
  int lf = open(lock, O_RDWR | O_CREAT | O_CLOEXEC, 0600);
  if (lf < 0 || flock(lf, LOCK_EX | LOCK_NB))
    return -1;
  int ctl = socket_local(cfg.control, true);
  if (ctl < 0) {
    close(lf);
    return -1;
  }
  state.started = time(NULL);
  auth_start();
  if (wait_for_auth(ctl)) {
    auth_stop();
    close(ctl);
    unlink(cfg.control);
    close(lf);
    return 0;
  }
  int l4 = listener(false, false), l6 = listener(true, false);
  if (l4 < 0) {
    if (l6 >= 0)
      close(l6);
    auth_stop();
    close(ctl);
    unlink(cfg.control);
    close(lf);
    return -1;
  }
  // IPv6 is optional: an IPv4-only network or kernel must not stop the gateway.
  pthread_mutex_lock(&mu);
  diagnostics_port = !strcmp(cfg.diagnostics, "off") ? 0 : cfg.port4;
  state.v6_listening = l6 >= 0;
  pthread_mutex_unlock(&mu);
  struct pollfd fds[3] = {{l4, POLLIN, 0}, {l6, POLLIN, 0}, {ctl, POLLIN, 0}};
  build_catalog(true);
  guide_restore();
  if (start_media()) {
    close(l4);
    close(l6);
    close(ctl);
    auth_stop();
    unlink(cfg.control);
    close(lf);
    return -1;
  }
  pthread_t source, guide;
  if (pthread_create(&source, NULL, scheduler, NULL) ||
      pthread_create(&guide, NULL, scheduler, &cfg)) {
    stop_media();
    auth_stop();
    close(l4);
    close(l6);
    close(ctl);
    unlink(cfg.control);
    close(lf);
    return -1;
  }
  pthread_attr_t attr;
  pthread_attr_init(&attr);
  pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
  pthread_attr_setstacksize(&attr, 256 * 1024);
  archive_start();
  note(l6 >= 0 ? "operator authentication complete; listening on IPv4 and IPv6"
               : "operator authentication complete; listening on IPv4 only");
  while (!stopping) {
    monitor_media();
    int rc = poll(fds, 3, 400);
    if (rc < 0 && errno != EINTR)
      break;
    if (rc <= 0)
      continue;
    for (int i = 0; i < 3; i++)
      if (fds[i].revents & POLLIN) {
        struct sockaddr_storage a = {0};
        socklen_t len = sizeof a;
        int fd = accept(fds[i].fd, (struct sockaddr *)&a, &len);
        if (fd < 0)
          continue;
        fcntl(fd, F_SETFD, FD_CLOEXEC);
        struct timeval tv = {i == 2 ? 1 : cfg.timeout, 0};
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
        setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
        if (i == 2) {
          control(fd);
          close(fd);
          continue;
        }
        uint32_t ip = i ? 0 : ntohl(((struct sockaddr_in *)&a)->sin_addr.s_addr);
        dispatch((Client){fd, i == 1, ip}, &attr);
      }
  }
  stopping = 1;
#ifdef GW_POOL
  pthread_mutex_lock(&mu);
  pthread_cond_broadcast(&work);
  pthread_mutex_unlock(&mu);
#endif
  request_refresh(); // Wake both schedulers for shutdown.
  for (int i = 0; i < 3; i++)
    close(fds[i].fd);
  unlink(cfg.control);
  archive_stop();
  stop_media();
  auth_stop();
  pthread_attr_destroy(&attr);
  pthread_join(source, NULL);
  pthread_join(guide, NULL);
  close(lf);
  return 0;
}
