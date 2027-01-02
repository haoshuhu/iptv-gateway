#pragma once
#include <arpa/inet.h>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <limits.h>
#include <netdb.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/file.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <zlib.h>
#define MAX_ROWS 512
#define DISPLAY_CAP 5
#define URL_CAP 2048
#define PATH_CAP 512
// clang-format off
#define NUMBERS(X) \
  X(port4, 1, 65535) \
  X(port6, 1, 65535) \
  X(uhd_clients, 0, 256) \
  X(clients, 1, 256) \
  X(buffers, 128, 262144) \
  X(workers, 1, 32) \
  X(max_files, 128, 1048576) \
  X(recv_buffer, 65536, 16777216) \
  X(timeout, 1, 180) \
  X(refresh, 1, 604800) \
  X(net_retry, 1, 86400) \
  X(operator_retry, 1, 86400) \
  X(logo_retry, 1, 86400) \
  X(logo_ttl, 60, 604800) \
  X(aux_clients, 2, 32) \
  X(epg_hour, 0, 23) \
  X(epg_minute, 0, 59) \
  X(epg_retry, 1, 86400) \
  X(epg_rate_kib, 0, 65536) \
  X(epg_deadline, 1, 7200) \
  X(epg_days_back, 0, 30) \
  X(epg_days_ahead, 0, 30) \
  X(min_channels, 1, MAX_ROWS) \
  X(min_programmes, 1, 10000000) \
  X(max_failures, 1, 512) \
  X(fallback_offset, 60, 604800) \
  X(default_duration, 1, 604800) \
  X(min_duration, 1, 604800) \
  X(max_duration, 1, 604800) \
  X(utc_offset, -720, 840) \
  X(log_level, 0, 4) \
  X(logo_max_bytes, 65536, 33554432)
#define OPTIONS(X) \
  X(host4, 64) X(lan,64) X(host6,64) X(interface,64) X(suffix6,64) \
  X(diagnostics,16) X(access4,16) X(access6,16) X(public_base4,320) X(public_base6,320) X(runtime,PATH_CAP) \
  X(logo_mode,16) X(channel_numbers,1024) X(iptv_interface,16)
#define AUTH(X) X(user_id,128) X(stbid,128) X(stbtype,128) X(stb_ua,512) \
  X(mac,32) X(lan_ip,64) X(stb_ip,64) X(easip,32) X(networkid,32) \
  X(serterminalno,32) X(des_key,16)
// clang-format on
typedef struct {
#define I(n, l, h) int n;
  NUMBERS(I)
#undef I
#define S(n, l) char n[l];
  OPTIONS(S)
#ifdef GW_TEST_FEED
  S(catalogue, 16)
  S(channels, PATH_CAP) S(playlist, URL_CAP) S(xmltv, URL_CAP)
#endif
      AUTH(S)
#undef S
          char access_token[129];
  char dir[PATH_CAP], token_path[PATH_CAP], media[PATH_CAP], socket[104],
      control[104], guide[PATH_CAP], cache[PATH_CAP];
  uint32_t network, mask;
  unsigned local_records;
} Settings;
typedef struct {
  char no[16], id[64], name[128], group[80], epgid[64], alias[128];
  char alt[64], number[DISPLAY_CAP];
  const char *live, *archive, *logo;
  bool withdrawn;
} Channel;
typedef struct {
  int n, catchup, refs, capacity;
  unsigned lineup_version;
  Channel *row;
  // Row + 1, zero for an empty slot. Only published catalogues are indexed.
  uint16_t numbers[2 * MAX_ROWS], ids[2 * MAX_ROWS];
  bool indexed;
} Catalog;
typedef struct {
  int channels, catchup, logos, programmes, epg_channels, discovered, active,
      source_fail, epg_fail;
  int active_uhd;
  int source_busy, epg_busy, media_up, image_count, image_bytes;
  int auth_state, auth_ready, auth_since, auth_checks;
  char auth_error_code[17], auth_error_tip[256];
  int v6_listening;
  uint64_t guide_revision;
  uint32_t guide_crc;
  uint64_t guide_bytes;
  time_t started, synced, epg_at;
} Health;
extern Settings cfg;
extern Health state;
extern pthread_mutex_t mu;
extern Catalog *catalog;
extern volatile sig_atomic_t stopping;
int fmt(char *out, size_t n, const char *pattern, ...)
    __attribute__((format(printf, 3, 4)));
char *trim(char *s);
bool key_ok(const char *value);
bool query(const char *q, const char *name, char *value, size_t len);
typedef enum { DENIED, DIRECT, LOCAL_DIRECT, TOKEN } Access;
Access playback_access(bool v6, uint32_t peer);
bool valid_token(const char *q);
int origin(bool v6, Access access, char *out, size_t n);
int init_config(const char *dir);
int configure(const char *dir);
int serve(void);
int control_request(const char *cmd);
int write_all(int fd, const void *data, size_t n);
int response(int fd, int status, const char *mime, const void *body,
             size_t len);
void error_response(int fd, int code);
int bind_iptv_interface(int fd);
int socket_local(const char *path, bool server);
int fetch(const char *url, void *out, size_t cap, size_t *len);
int relay(int fd, const char *url);
int start_media(void);
void stop_media(void);
int monitor_media(void);
int build_catalog(bool cached);
Catalog *catalog_acquire(void);
void catalog_release(Catalog *c);
int catalog_id(const Catalog *c, const char *id);
const Channel *lookup(const Catalog *c, const char *no);
bool assign_url(const char **dest, const char *value);
int logo_address(char *out, size_t len, const char *host, const Channel *ch,
                 bool gated);
int fetch_bytes(const char *url, unsigned char **out, size_t cap, size_t *len);
int save_feed(const char *url, const char *path);
bool builtin_mode(void);
void logo_stats(Health *h);
bool matches_etag(const char *headers, const char *etag);
void cached_response(int fd, const char *etag, const char *mime,
                     const void *body, size_t size,
                     int (*send_data)(int, const void *, size_t));
void logo_get(int fd, const char *no, const char *headers);
void playlist_get(int fd, bool v6, Access access);
int stream_url(const Channel *ch, const char *q, char *url, size_t len,
               time_t now);
typedef struct {
  int missing, future, reused, fallback, requests, retries;
  char gaps[1536];
} GuideReport;
extern GuideReport guide_report; // protected by mu
int guide_build(void);
int guide_restore(void);
#ifdef __APPLE__
void guide_warm(void);
#endif
void guide_get(int fd, bool gzip, bool v6, Access access, const char *headers);
time_t next_epg(time_t now);
int source_delay(int status);
void *scheduler(void *arg);
void request_refresh(void);
void request_guide_refresh(void);
void note(const char *event);
int save_source(const char *url, const char *path, time_t deadline);
