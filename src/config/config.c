#include "defaults.h"
#include "gw.h"
#include "platform/platform.h"
#ifdef GW_ROUTER
#include <sys/vfs.h>
#endif

static int random_token(char *out, size_t cap) {
  unsigned char r[24];
  int fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
  if (fd < 0)
    return -1;
  ssize_t n = read(fd, r, sizeof r);
  close(fd);
  if (n != (ssize_t)sizeof r || cap < sizeof r * 2 + 1)
    return -1;
  for (size_t i = 0; i < sizeof r; i++)
    snprintf(out + i * 2, 3, "%02x", r[i]);
  out[sizeof r * 2] = 0;
  return 0;
}

static int seed_file(const char *dir, const char *name, const char *data) {
  char path[PATH_CAP];
  if (fmt(path, sizeof path, "%s/%s", dir, name) < 0)
    return -1;
  int fd = open(path, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0600);
  if (fd < 0)
    return errno == EEXIST ? 0 : -1;
  int rc = write_all(fd, data, strlen(data));
  if (close(fd))
    rc = -1;
  if (rc)
    unlink(path);
  return rc;
}

static int seed_token(const char *dir) {
  char path[PATH_CAP], token[64];
  if (fmt(path, sizeof path, "%s/viewer.token", dir) < 0 ||
      random_token(token, sizeof token))
    return -1;
  int fd = open(path, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0600);
  if (fd < 0)
    return errno == EEXIST ? 0 : -1;
  int rc = dprintf(fd, "%s\n", token) < 0;
  if (close(fd))
    rc = -1;
  if (rc)
    unlink(path);
  return rc;
}

int init_config(const char *dir) {
  if (dir[0] != '/' || strlen(dir) > PATH_CAP - 45)
    return -1;
  char tmp[PATH_CAP];
  strcpy(tmp, dir);
  for (char *p = tmp + 1; *p; p++)
    if (*p == '/') {
      *p = 0;
      if (mkdir(tmp, 0700) && errno != EEXIST)
        return -1;
      *p = '/';
    }
  if (mkdir(dir, 0700) && errno != EEXIST)
    return -1;
  return seed_file(dir, "defaults.conf", builtin) ||
                 seed_file(dir, "user.conf", user_template) || seed_token(dir)
             ? -1
             : 0;
}

/* Every field in user.conf is used by the challenge-login exchange or by the
 * device requests that follow it.  Values are checked and kept only in
 * memory.  No credential or identifier is sent to a health endpoint,
 * playlist, guide or log. */
enum record_type { RECORD_ID, RECORD_MAC, RECORD_IPV4, RECORD_MODEL, RECORD_UA };
static const struct {
  const char *name;
  enum record_type type;
} records[] = {
    {"user_id", RECORD_ID},   {"stbid", RECORD_ID},
    {"mac", RECORD_MAC},      {"lan_ip", RECORD_IPV4},
    {"stb_ip", RECORD_IPV4},  {"easip", RECORD_IPV4},
    {"networkid", RECORD_ID}, {"serterminalno", RECORD_ID},
    {"stbtype", RECORD_MODEL}, {"stb_ua", RECORD_UA},
};
static bool valid_record(enum record_type type, const char *s) {
  if (!*s)
    return false;
  if (type == RECORD_IPV4) {
    struct in_addr ip;
    return inet_pton(AF_INET, s, &ip) == 1;
  }
  size_t n = strlen(s);
  if (type == RECORD_MAC) {
    if (n != 12 && (n != 17 || (s[2] != ':' && s[2] != '-')))
      return false;
    for (size_t i = 0; i < n; i++)
      if (n == 17 && i % 3 == 2 ? s[i] != s[2] : !isxdigit((unsigned char)s[i]))
        return false;
    return true;
  }
  if (type == RECORD_MODEL || type == RECORD_UA) {
    size_t n = strlen(s);
    if (n > (type == RECORD_MODEL ? 127 : 511))
      return false;
    for (const unsigned char *p = (const unsigned char *)s; *p; p++)
      if (*p < 0x20 || *p > 0x7e)
        return false;
    return true;
  }
  if (n > 128)
    return false;
  for (; *s; s++)
    if (iscntrl((unsigned char)*s) || isspace((unsigned char)*s))
      return false;
  return true;
}

static int parse(char *text, bool personal) {
  bool seen[sizeof records / sizeof records[0]] = {0};
  bool seen_key = false;
  char *s = text, *line;
  int lineno = 0;
  while ((line = strsep(&s, "\n"))) {
    lineno++;
    line = trim(line);
    if (!*line || *line == '#')
      continue;
    char *v = strchr(line, '=');
    if (!v)
      goto bad;
    *v++ = 0;
    v = trim(v);
    line = trim(line);
#define S(n, l)                                                                \
  if (!strcmp(line, #n)) {                                                     \
    if (strlen(v) >= sizeof cfg.n)                                             \
      goto bad;                                                                \
    strcpy(cfg.n, v);                                                          \
    continue;                                                                  \
  }
    if (personal) {
      if (!strcmp(line, "des_key")) {
        if (seen_key || strlen(v) != 8 || strpbrk(v, " \t\r\n"))
          goto bad;
        strcpy(cfg.des_key, v);
        seen_key = true;
        continue;
      }
      {
#define SET_FIELD(i, f)                                                        \
  if (!strcmp(line, #f)) {                                                     \
    if (seen[i] || strlen(v) >= sizeof cfg.f)                                  \
      goto bad;                                                                \
    strcpy(cfg.f, v);                                                          \
    seen[i] = true;                                                            \
    continue;                                                                  \
  }
        SET_FIELD(0, user_id)
        SET_FIELD(1, stbid)
        SET_FIELD(2, mac)
        SET_FIELD(3, lan_ip)
        SET_FIELD(4, stb_ip)
        SET_FIELD(5, easip)
        SET_FIELD(6, networkid)
        SET_FIELD(7, serterminalno)
        SET_FIELD(8, stbtype)
        SET_FIELD(9, stb_ua)
#undef SET_FIELD
      }
      goto bad;
    } else {
      OPTIONS(S)
#ifdef GW_TEST_FEED
      S(catalogue, 16)
      S(channels, PATH_CAP)
      S(playlist, URL_CAP)
      S(xmltv, URL_CAP)
#else
      // Old stock profiles had a fixed selection and three unused empty fields.
      if ((!strcmp(line, "catalogue") && !strcmp(v, "tianjin")) ||
          (!*v && (!strcmp(line, "playlist") || !strcmp(line, "xmltv") ||
                   !strcmp(line, "channels"))) ||
          (!strcmp(line, "source_retry") && *v &&
           strspn(v, "0123456789") == strlen(v)))
        continue;
#endif
#undef S
      char *tail;
      long a = strtol(v, &tail, 10);
      if (!*v || *tail)
        goto bad;
#define I(n, l, h)                                                             \
  if (!strcmp(line, #n)) {                                                     \
    if (a < (l) || a > (h))                                                    \
      goto bad;                                                                \
    cfg.n = (int)a;                                                            \
    continue;                                                                  \
  }
      NUMBERS(I)
#undef I
      goto bad;
    }
  bad:
    fprintf(stderr, "%s 配置的第 %d 行无效\n",
            personal ? "user.conf" : "defaults.conf", lineno);
    return -1;
  }
  if (personal) {
    bool missing = !seen_key;
    for (size_t i = 0; i < sizeof records / sizeof records[0]; i++)
      if (!seen[i])
        missing = true;
    if (missing) {
      fprintf(stderr,
              "用户配置缺项。请按 user.conf.example 填齐本户十一项资料，"
              "或使用 iptv-provision 从首次鉴权抓包生成。\n");
      return -1;
    }
    const char *values[] = {
        cfg.user_id, cfg.stbid, cfg.mac, cfg.lan_ip, cfg.stb_ip, cfg.easip,
        cfg.networkid, cfg.serterminalno, cfg.stbtype, cfg.stb_ua,
    };
    for (size_t i = 0; i < sizeof records / sizeof records[0]; i++)
      if (!valid_record(records[i].type, values[i])) {
        fprintf(stderr, "用户配置的 %s 字段无效。\n", records[i].name);
        return -1;
      }
  }
  return 0;
}

static int load(const char *name, bool private) {
  char path[PATH_CAP], buf[32768];
  if (fmt(path, sizeof path, "%s/%s", cfg.dir, name) < 0)
    return -1;
  int fd = open(path, O_RDONLY | O_NOFOLLOW);
  if (fd < 0)
    return -1;
  struct stat st;
  if (fstat(fd, &st) || !S_ISREG(st.st_mode) ||
      st.st_size >= (off_t)sizeof buf ||
      (private && ((st.st_mode & 0077) || st.st_uid != geteuid()))) {
    close(fd);
    return -1;
  }
  ssize_t n = read(fd, buf, sizeof buf - 1);
  close(fd);
  if (n != st.st_size || n <= 0)
    return -1;
  buf[n] = 0;
  int rc = parse(buf, private);
  if (private) {
    volatile char *p = buf;
    for (ssize_t i = 0; i < n; ++i)
      p[i] = 0;
  }
  return rc;
}

// Only an explicitly configured HTTPS origin can receive embedded viewer
// tokens. Never derive this value from Host or forwarded headers.
static bool valid_origin(const char *value) {
  if (!*value)
    return true;
  const char *h;
  if (!strncmp(value, "https://", 8))
    h = value + 8;
  else if (!strncmp(value, "http://", 7))
    h = value + 7;
  else
    return false;
  const char *port;
  if (*h == '[') {
    const char *end = strchr(++h, ']');
    char addr[INET6_ADDRSTRLEN];
    struct in6_addr v6;
    if (!end || end == h || (size_t)(end - h) >= sizeof addr ||
        (end[1] && end[1] != ':'))
      return false;
    memcpy(addr, h, end - h);
    addr[end - h] = 0;
    if (inet_pton(AF_INET6, addr, &v6) != 1)
      return false;
    port = end[1] ? end + 1 : NULL;
  } else {
    port = strchr(h, ':');
    size_t len = port ? (size_t)(port - h) : strlen(h);
    if (!len || len > 253)
      return false;
    size_t label = 0;
    for (size_t i = 0; i < len; i++) {
      unsigned char ch = h[i];
      if (ch == '.') {
        if (!label || h[i - 1] == '-')
          return false;
        label = 0;
      } else if ((isalnum(ch) || (ch == '-' && label)) && ++label <= 63)
        continue;
      else
        return false;
    }
    if (!label || h[len - 1] == '-')
      return false;
  }
  if (!port)
    return true;
  port++;
  if (!*port || strlen(port) > 5 || strspn(port, "0123456789") != strlen(port))
    return false;
  return atoi(port) > 0 && atoi(port) <= 65535;
}
#ifdef GW_TEST_FEED
static bool source_type(const char *s) {
  return !*s || *s == '/' ||
         (!strncmp(s, "http://", 7) && s[7] && !strpbrk(s, " \r\t\n") &&
          strchr(s + 7, '/'));
}

#endif
static int load_token(void) {
  int fd = open(cfg.token_path, O_RDONLY | O_NOFOLLOW);
  if (fd < 0)
    return -1;
  struct stat st;
  if (fstat(fd, &st) || !S_ISREG(st.st_mode) || (st.st_mode & 0077) ||
      st.st_uid != geteuid() || st.st_size > 128) {
    close(fd);
    return -1;
  }
  char buf[129];
  ssize_t n = read(fd, buf, sizeof buf - 1);
  close(fd);
  if (n <= 0)
    return -1;
  buf[n] = 0;
  char *v = trim(buf);
  if (strlen(v) < 32 || strlen(v) > 128 || !key_ok(v))
    return -1;
  strcpy(cfg.access_token, v);
  volatile char *p = buf;
  for (ssize_t i = 0; i < n; ++i)
    p[i] = 0;
  return 0;
}

int configure(const char *dir) {
  if (dir[0] != '/' || strlen(dir) > PATH_CAP - 45)
    return -1;
  strcpy(cfg.dir, dir);
  char defs[sizeof builtin];
  strcpy(defs, builtin);
  if (parse(defs, false))
    return -1;
  // Old installations lack these keys. Preserve their original restrictions.
  strcpy(cfg.access4, "legacy");
  strcpy(cfg.access6, "token");
  if (load("defaults.conf", false) || load("user.conf", true))
    return -1;
  if (strcmp(cfg.diagnostics, "local") && strcmp(cfg.diagnostics, "lan") &&
      strcmp(cfg.diagnostics, "off")) {
    fprintf(stderr, "diagnostics 只支持 local、lan 或 off。\n");
    return -1;
  }
  if (!strcmp(cfg.access4, "legacy"))
    strcpy(cfg.access4, *cfg.public_base4 ? "lan_token" : "lan");
  if ((strcmp(cfg.access4, "open") && strcmp(cfg.access4, "token") &&
       strcmp(cfg.access4, "wan_token") && strcmp(cfg.access4, "lan") &&
       strcmp(cfg.access4, "lan_token")) ||
      (strcmp(cfg.access6, "open") && strcmp(cfg.access6, "token"))) {
    fprintf(stderr, "access4 或 access6 访问策略无效，请检查 defaults.conf。\n");
    return -1;
  }
  if (fmt(cfg.token_path, sizeof cfg.token_path, "%s/viewer.token", dir) < 0 ||
      load_token())
    return -1;
  // The documented example uses an all-zero account number.
  if (!strcmp(cfg.user_id, "000000000000"))
    return -1;
  if (!strcmp(cfg.des_key, "Demo!47X") ||
      !strcmp(cfg.user_id, "120126471853") ||
      !strcmp(cfg.stbid, "544A202612154728A35C916BE280DF74"))
    return -1;
  if (*cfg.iptv_interface) {
#ifdef __APPLE__
    if (!key_ok(cfg.iptv_interface))
      return -1;
#else
    fprintf(stderr, "iptv_interface 仅适用于 macOS，其他平台请留空。\n");
    return -1;
#endif
  }
  if (configure_numbers()) {
    fprintf(stderr,
            "channel_numbers 无效，请检查平台号、三位或四位显示号及重复项。\n");
    return -1;
  }
  if (strcmp(cfg.logo_mode, "cache") && strcmp(cfg.logo_mode, "direct")) {
    fprintf(stderr, "logo_mode 只支持 cache（推荐）或 direct（仅专网直连）。\n");
    return -1;
  }
  if (!valid_origin(cfg.public_base4) || !valid_origin(cfg.public_base6) ||
#ifdef GW_TEST_FEED
      !source_type(cfg.playlist) || !source_type(cfg.xmltv) ||
      (!builtin_mode() && strcmp(cfg.catalogue, "custom")) ||
      (builtin_mode() && *cfg.channels) ||
      (*cfg.channels && *cfg.channels != '/') ||
#endif
      (!strcmp(cfg.logo_mode, "direct") &&
       (*cfg.public_base4 || *cfg.public_base6)) ||
      cfg.port4 == cfg.port6 || cfg.default_duration < cfg.min_duration ||
      cfg.max_duration < cfg.default_duration || !cfg.des_key[0])
    return -1;
  struct in_addr ip;
  struct in6_addr v6;
  if (inet_pton(AF_INET, cfg.host4, &ip) != 1 ||
      (*cfg.host6 && inet_pton(AF_INET6, cfg.host6, &v6) != 1))
    return -1;
  char net[64], *end;
  strcpy(net, cfg.lan);
  char *slash = strchr(net, '/');
  if (!slash)
    return -1;
  *slash++ = 0;
  long prefix = strtol(slash, &end, 10);
  if (!*slash || *end || prefix < 1 || prefix > 32 ||
      inet_pton(AF_INET, net, &ip) != 1)
    return -1;
  cfg.mask = UINT32_MAX << (32 - prefix);
  cfg.network = ntohl(ip.s_addr) & cfg.mask;
  if (!strcmp(cfg.runtime, "auto"))
    *cfg.runtime = 0;
  if (strlen(cfg.runtime) > PATH_CAP - 40)
    return -1;
#ifdef GW_ROUTER
  if (!*cfg.runtime)
    strcpy(cfg.runtime, "/tmp/iptv-gateway");
  if (strncmp(cfg.runtime, "/tmp/", 5) || strstr(cfg.runtime, "..") ||
      strchr(cfg.runtime + 5, '/'))
    return -1;
  struct statfs fs;
  if (statfs("/tmp", &fs) || fs.f_type != 0x01021994)
    return -1;
#endif
  if (!*cfg.runtime && fmt(cfg.runtime, sizeof cfg.runtime, "%s/run", dir) < 0)
    return -1;
  if (*cfg.runtime != '/' || strpbrk(cfg.runtime, " \t\r\n") ||
      fmt(cfg.socket, sizeof cfg.socket, "%s/media.sock", cfg.runtime) < 0 ||
      fmt(cfg.control, sizeof cfg.control, "%s/ctl.sock", cfg.runtime) < 0)
    return -1;
  fmt(cfg.guide, sizeof cfg.guide, "%s/guide.gz", cfg.runtime);
  fmt(cfg.cache, sizeof cfg.cache, "%s/feed.m3u", cfg.runtime);
  if (mkdir(cfg.runtime, 0700) && errno != EEXIST)
    return -1;
  struct stat st;
  if (lstat(cfg.runtime, &st) || !S_ISDIR(st.st_mode) || (st.st_mode & 077) ||
      st.st_uid != geteuid())
    return -1;
#ifdef GW_ROUTER
  if (statfs(cfg.runtime, &fs) || fs.f_type != 0x01021994)
    return -1;
#endif
  int off = cfg.utc_offset;
  char tz[40];
  snprintf(tz, sizeof tz, "LOC%c%d:%02d", off >= 0 ? '-' : '+', abs(off) / 60,
           abs(off) % 60);
  setenv("TZ", tz, 1);
  tzset();
  return 0;
}
