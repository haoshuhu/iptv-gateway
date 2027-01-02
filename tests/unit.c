#include "archive/auth.h"
#include "gateway/diagnostics.h"
#include "archive/catchup.h"
#include "platform/platform.h"
#undef NDEBUG
#include <assert.h>
static void *cold_worker(void *arg) {
  int listener = *(int *)arg;
  for (int i = 0; i < 4; i++) {
    struct pollfd p = {listener, POLLIN, 0};
    assert(poll(&p, 1, 3000) == 1);
    int fd = accept(listener, NULL, NULL);
    assert(fd >= 0);
    char request[512] = {0};
    assert(read(fd, request, sizeof request - 1) > 0);
    assert(strstr(request, "GET /rtp/"));
    if (i == 1 || i == 3) {
      struct pollfd upstream = {fd, POLLIN, 0};
      assert(poll(&upstream, 1, i == 1 ? 3500 : 600) == 1);
      assert(read(fd, request, 1) == 0);
      close(fd);
      continue;
    }
    if (i < 2) {
      const char reply[] = "HTTP/1.1 503 Busy\r\n\r\n";
      assert(!write_all(fd, reply, sizeof reply - 1));
    } else {
      const char reply[] = "HTTP/1.1 200 OK\r\n\r\n";
      char ts[1316] = {0};
      for (int j = 0; j < 7; j++)
        ts[j * 188] = 0x47;
      assert(!write_all(fd, reply, sizeof reply - 1));
      assert(!write_all(fd, ts, sizeof ts));
    }
    close(fd);
  }
  return NULL;
}
static void cold_join(void) {
  char dir[] = "/tmp/iptv-join-XXXXXX";
  assert(mkdtemp(dir));
  assert(fmt(cfg.socket, sizeof cfg.socket, "%s/media", dir) > 0);
  int listener = socket_local(cfg.socket, true);
  assert(listener >= 0);
  cfg.timeout = 12;
  pthread_t worker;
  assert(!pthread_create(&worker, NULL, cold_worker, &listener));
  for (int i = 0; i < 2; i++) {
    int pair[2];
    assert(!socketpair(AF_UNIX, SOCK_STREAM, 0, pair));
    int rc = relay(pair[0], "rtp://fixture.invalid:1234");
    close(pair[0]);
    char data[2048] = {0};
    ssize_t n = recv(pair[1], data, sizeof data - 1, MSG_WAITALL);
    assert(n > 0);
    if (!i)
      assert(rc < 0 && strstr(data, "503 Service Unavailable"));
    else {
      char *body = strstr(data, "\r\n\r\n");
      assert(!rc && strstr(data, "200 OK") && body);
      assert(data + n - (body + 4) == 1316 && body[4] == 0x47);
    }
    close(pair[1]);
  }
  int gone[2];
  assert(!socketpair(AF_UNIX, SOCK_STREAM, 0, gone));
  close(gone[1]);
  assert(relay(gone[0], "rtp://fixture.invalid:1234") < 0);
  close(gone[0]);
  pthread_join(worker, NULL);
  close(listener);
  unlink(cfg.socket);
  rmdir(dir);
  puts("PASS: immediate rejection and bounded cold multicast recovery");
}
// A retained channel detail or failed playback is not a listing decision.
static void lineup_test(void) {
  Catalog c = {.n = 10};
  c.row = calloc(c.n, sizeof *c.row);
  assert(c.row);
  char info[1500] = "", mapping[256] = "", data[2500];
  for (int i = 0; i < c.n; i++) {
    snprintf(c.row[i].no, sizeof c.row[i].no, "%d", 100 + i);
    strcpy(c.row[i].epgid, "demo");
    snprintf(info + strlen(info), sizeof info - strlen(info),
             "%s\"%d\":{\"vnum\":\"%d\",\"channelId\":\"demo\"}",
             i ? "," : "", 100 + i, i);
    snprintf(mapping + strlen(mapping), sizeof mapping - strlen(mapping),
             "%s\"%d\":\"%d\"", i ? "," : "", i, 100 + i);
  }
  const char *full = "\"0\",\"1\",\"2\",\"3\",\"4\",\"5\",\"6\",\"7\",\"8\",\"9\"";
  const char *less = full + 4;
  const char *a[] = {less, less, full, full, full, full + 8};
  const char *b[] = {full, less, less, full, full, full + 8};
  unsigned rev[] = {1, 2, 3, 1, 4, 5};
  unsigned expected[] = {0, 2, 2, 2, 4, 4};
  for (int i = 0; i < 6; i++) {
    int n = fmt(data, sizeof data,
                "{\"channnelInfo\":{%s},\"vnumMap\":{%s},\"vnums\":[%s],"
                "\"displayList\":[{\"vnums\":[%s]}],\"version\":\"%u\"}",
                info, mapping, a[i], b[i], rev[i]);
    assert(n > 0 && parse_index(&c, data, n) == 0);
    assert(c.lineup_version == expected[i]);
    assert(c.row[0].withdrawn == (expected[i] == 2));
    for (int j = 1; j < c.n; j++)
      assert(!c.row[j].withdrawn);
  }
  free(c.row);
}

int main(void) {
  lineup_test();
  cold_join();
  char from[32], to[32];
  assert(archive_probe_window(1709222400, from, sizeof from, to, sizeof to));
  assert(!strcmp(from, "2024-02-29+20:00:00") && !strcmp(to, "2024-02-29+23:00:00"));
  assert(archive_probe_window(1740758400, from, sizeof from, to, sizeof to));
  assert(!strcmp(from, "2025-02-28+20:00:00") && !strcmp(to, "2025-02-28+23:00:00"));
  assert(archive_probe_window(1767196800, from, sizeof from, to, sizeof to));
  assert(!strcmp(from, "2025-12-31+20:00:00") && !strcmp(to, "2025-12-31+23:00:00"));
  assert(archive_probe_window(1767196799, from, sizeof from, to, sizeof to));
  assert(!strcmp(from, "2025-12-30+20:00:00") && !strcmp(to, "2025-12-30+23:00:00"));
  setenv("TZ", "LOC-8", 1);
  tzset();
  cfg.network = 0xc0000200;
  cfg.mask = 0xffffff00;
  strcpy(cfg.access4, "lan");
  assert(playback_access(false, 0x7f000001) == DIRECT);
  assert(playback_access(false, 0xc0000247) == DIRECT);
  assert(playback_access(false, 0xc0000347) == DENIED);
  strcpy(cfg.access4, "wan_token");
  assert(playback_access(false, 0xc0000247) == LOCAL_DIRECT);
  assert(playback_access(false, 0xc0000347) == TOKEN);
  strcpy(cfg.public_base4, "http://tv.example.org:35443");
  strcpy(cfg.host4, "192.0.2.10");
  cfg.port4 = 31090;
  char base[320];
  const char *home = " HTTP/1.1\r\nHost: 192.0.2.10:31090\r\n\r\n";
  const char *loop = " HTTP/1.1\r\nHost: localhost:18090\r\n\r\n";
  strcpy(cfg.diagnostics, "local");
  assert(diagnostics_allowed(false, INADDR_LOOPBACK, loop, true));
  assert(!diagnostics_allowed(false, 0xc0000247, home, false));
  strcpy(cfg.diagnostics, "lan");
  assert(diagnostics_allowed(false, 0xc0000247, home, false));
  assert(!diagnostics_allowed(false, 0xc0000247, home, true));
  assert(!diagnostics_allowed(false, 0xc0000347, home, false));
  assert(!diagnostics_allowed(false, 0xc0000247, loop, false));
  assert(!diagnostics_allowed(true, 0xc0000247, home, false));
  assert(!diagnostics_allowed(false, 0xc0000247,
      " HTTP/1.1\r\nHost: 192.0.2.10:31090\r\nHost: other\r\n\r\n", false));
  strcpy(cfg.diagnostics, "off");
  assert(!diagnostics_allowed(false, INADDR_LOOPBACK, loop, false));
  assert(origin(false, LOCAL_DIRECT, base, sizeof base) > 0);
  assert(!strcmp(base, "http://192.0.2.10:31090"));
  assert(origin(false, TOKEN, base, sizeof base) > 0);
  assert(!strcmp(base, cfg.public_base4));
  strcpy(cfg.access4, "open");
  assert(playback_access(false, 0xc0000347) == DIRECT);
  strcpy(cfg.access4, "token");
  assert(playback_access(false, 0xc0000247) == TOKEN);
  strcpy(cfg.access6, "open");
  assert(playback_access(true, 0) == DIRECT);
  strcpy(cfg.access6, "token");
  assert(playback_access(true, 0) == TOKEN);
  *cfg.public_base4 = 0;
  cfg.min_duration = 60;
  cfg.max_duration = 21600;
  cfg.default_duration = 3600;
  cfg.fallback_offset = 7200;
  cfg.refresh = 21600;
  assert(auth_des_selftest());
  cfg.operator_retry = 900;
  cfg.net_retry = 60;
  cfg.epg_hour = 4;
  cfg.epg_minute = 30;
  struct tm tm = {.tm_year = 126, .tm_mon = 0, .tm_mday = 2, .tm_hour = 1};
  time_t now = mktime(&tm);
  assert(next_epg(now) - now == 12600);
  assert(next_epg(now + 12600) == now + 12600 + 86400);
  assert(source_delay(200) == 21600 && source_delay(403) == 900 &&
         source_delay(401) == 900 && source_delay(502) == 60);
  Channel ch = {.archive = "http://localhost/replay?id=1"};
  char u[4096];
  assert(stream_url(&ch, "", u, sizeof u, now) == 200);
  assert(strstr(u, "&b=20260101230000&e=20260102000000&d=3600"));
  assert(stream_url(&ch, "b=20260101120000&d=2", u, sizeof u, now) == 200 &&
         strstr(u, "&e=20260101120100&d=60"));
  assert(stream_url(&ch, "b=20260101120000&d=30000", u, sizeof u, now) == 200 &&
         strstr(u, "&e=20260101180000&d=21600"));
  assert(stream_url(&ch, "b=20260101120000&e=20260101121500&d=3", u, sizeof u,
                    now) == 200 &&
         strstr(u, "&d=900"));
  assert(stream_url(&ch, "b=20260230120000", u, sizeof u, now) == 400);
  assert(stream_url(&ch, "b=20260101120000&e=20250101120000", u, sizeof u,
                    now) == 400);
  const char *invalid[] = {"301:002",   "301:801,301:802", "301:000",
                           "301:7",     "301:800,",        "301:801,302:801",
                           "70001:999", "301:a88", "301:0001", "301:10000",
                           "301:8101", "658:101"};
  for (size_t i = 0; i < sizeof invalid / sizeof invalid[0]; i++) {
    strcpy(cfg.channel_numbers, invalid[i]);
    assert(configure_numbers() != 0);
  }
  strcpy(cfg.channel_numbers, "658:9001,301:000");
  assert(!configure_numbers());
  strcpy(cfg.channel_numbers, "301:002,302:001");
  assert(!configure_numbers());
  Catalog *list = calloc(1, sizeof *list);
  assert(list);
  list->refs = 1;
  assert(!platform_catalog(list, NULL, false) && list->n == 131);
  assert(!lookup(list, "402") && !lookup(list, "438"));
  const Channel *one = lookup(list, "301"), *two = lookup(list, "302");
  assert(one && two);
  assert(!strcmp(one->number, "002") && !strcmp(one->id, "001"));
  assert(!strcmp(two->number, "001") && !strcmp(two->id, "002"));
  // Changing tvg-chno must not break XMLTV association or the platform URL.
  FILE *playlist = tmpfile();
  assert(playlist);
  strcpy(cfg.host4, "127.0.0.1");
  cfg.port4 = 31090;
  catalog = list;
  state.guide_crc = 0x1a2b3c4dU;
  state.guide_bytes = 0x56789ULL;
  playlist_get(fileno(playlist), false, DIRECT);
  catalog = NULL;
  rewind(playlist);
  char first[4096];
  size_t n = fread(first, 1, sizeof first - 1, playlist);
  first[n] = 0;
  fclose(playlist);
  assert(strstr(first, "tvg-id=\"001\" tvg-chno=\"002\""));
  assert(strstr(first, "url-tvg=\"http://127.0.0.1:31090/epgiptv.gz?"
                       "v=1a2b3c4d-56789\""));
  assert(strstr(first, "x-tvg-url=\"http://127.0.0.1:31090/epgiptv.gz?"
                        "v=1a2b3c4d-56789\""));
  assert(strstr(first, "/tv?ch=301\n"));
  strcpy(cfg.channel_numbers, "builtin");
  assert(!configure_numbers());
  char data[1024];
  fmt(data, sizeof data,
      "{\"channnelInfo\":{\"%s\":{\"channelId\":\"guide7\",\"picUrl\":{"
      "\"type58\":\"demo.png\"}},\"9001\":{\"channelId\":\"extra\"}}}",
      one->no);
  assert(parse_index(list, data, strlen(data)) == 1);
  assert(!strcmp(one->epgid, "guide7") && !strcmp(one->logo, "demo.png"));
  assert(parse_index(list, data, strlen(data) - 3) < 0);
  Channel items[] = {{.no = "301",
                      .live = "http://localhost/unused",
                      .archive = "http://localhost/media?ch=301"},
                     {.no = "9001", .archive = "http://localhost/unknown"}};
  Catalog feed = {.n = 2, .row = items};
  Catalog *combined = calloc(1, sizeof *combined);
  assert(combined && !platform_catalog(combined, &feed, false));
  combined->refs = 1;
  const Channel *matched = lookup(combined, "301");
  assert(matched && matched->archive && matched->live);
  assert(!strcmp(matched->number, "001"));
  const Channel *hd = lookup(combined, "335"), *uhd = lookup(combined, "648");
  assert(hd && uhd && !strcmp(hd->number, "101") && !strcmp(uhd->number, "8101"));
  assert(!strcmp(hd->id, "hd335") && !strcmp(uhd->id, "101"));
  const Channel *tj4k = lookup(combined, "658"), *cctv4 = lookup(combined, "646");
  const Channel *cctv16 = lookup(combined, "668"), *live4k = lookup(combined, "719");
  const Channel *multi4k = lookup(combined, "405"), *hdtest = lookup(combined, "984");
  const Channel *uhdtest = lookup(combined, "986");
  assert(tj4k && cctv4 && cctv16 && live4k && multi4k && hdtest && uhdtest);
  assert(!strcmp(tj4k->number, "000") && !strcmp(tj4k->id, "030"));
  assert(!strcmp(cctv4->number, "076") && !strcmp(cctv16->number, "077") &&
         !strcmp(cctv16->id, "066"));
  assert(!strcmp(live4k->number, "8100") && !strcmp(live4k->id, "140"));
  assert(atoi(live4k->number) + 1 == atoi(uhd->number));
  assert(!strcmp(multi4k->number, "631") && !strcmp(multi4k->id, "605"));
  assert(!strcmp(hdtest->number, "9984") && !strcmp(hdtest->id, "hd984"));
  assert(!strcmp(uhdtest->number, "9986") && !strcmp(uhdtest->id, "141"));
  int tests = 0;
  for (int i = 1; i < combined->n; i++)
    assert(atoi(combined->row[i - 1].number) < atoi(combined->row[i].number));
  for (int i = 0; i < combined->n; i++)
    if (strstr(combined->row[i].name, "测试")) {
      assert(atoi(combined->row[i].number) >= 9000 &&
             atoi(combined->row[i].number) <= 9999);
      tests++;
    }
  assert(tests == 2);
  strcpy(cfg.channel_numbers, "658:9001");
  assert(!configure_numbers());
  assert(!strcmp(matched->live, one->live) && !strcmp(matched->id, one->id));
  assert(!lookup(combined, "9001") && combined->n == list->n);
  assert(stream_url(matched, "b=20261214190000&e=20261214193000", u, sizeof u,
                    now) == 200);
  assert(!strcmp(u, "http://localhost/"
                    "media?ch=301&b=20261214190000&e=20261214193000&d=1800"));
  assert(stream_url(lookup(combined, "302"), "b=20261214190000", u, sizeof u,
                    now) == 404);
  catalog_release(combined);
  catalog_release(list);
  puts("PASS: optional archive mapping preserves built-in live sources");
  puts("PASS: 131 visible stations, metadata refresh, malformed index "
       "rejected");
  puts(
      "PASS: scheduler, midnight fallback, explicit times and duration bounds");
}
