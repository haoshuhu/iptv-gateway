#include "gateway/diagnostics.h"
#include "archive/auth.h"
#include "archive/catchup.h"
#include "epg/parser.h"

int64_t elapsed_ms(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

#ifndef GW_HEADLESS
typedef struct {
  int64_t start, first, sample, ended;
  time_t requested;
  char channel[16];
  bool replay, v6;
#ifdef __APPLE__
  uint64_t bytes, blocked, rate, max_write, max_gap;
  int64_t last_write;
#endif
  Event result;
} Viewer;

typedef struct {
  time_t hour;
  unsigned count[PLAY_EVENTS];
} Bucket;

static const char *const labels[PLAY_EVENTS] = {
    "播放请求",       "成功起播",       "组播等待超时", "总路数已满",
    "超高清已满",     "回看取址失败",   "会话未就绪",   "媒体服务异常",
    "起播前连接断开", "未收到有效视频", "组播重试",     "重试后起播",
    "HTTP 连接已满",  "请求参数错误"};
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static Bucket buckets[24];
static Viewer viewers[256], recent[16];
static unsigned head;
static _Thread_local Viewer current;
static _Thread_local int index_in_table = -1;

void play_event(Event event) {
  time_t hour = time(NULL) / 3600;
  pthread_mutex_lock(&lock);
  Bucket *b = &buckets[(unsigned)hour % 24];
  if (b->hour != hour)
    *b = (Bucket){.hour = hour};
  b->count[event]++;
  pthread_mutex_unlock(&lock);
  if (event != PLAY_HTTP_FULL)
    current.result = event;
}

void play_start(const char *no, bool v6, bool replay) {
  current = (Viewer){.requested = time(NULL),
                     .start = elapsed_ms(),
                     .v6 = v6,
                     .replay = replay};
  fmt(current.channel, sizeof current.channel, "%s", no);
  play_event(PLAY_REQUEST);
  pthread_mutex_lock(&lock);
  for (int i = 0; i < cfg.clients; i++) {
    if (!viewers[i].channel[0]) {
      index_in_table = i;
      viewers[i] = current;
      break;
    }
  }
  pthread_mutex_unlock(&lock);
}

static void publish(void) {
  if (index_in_table < 0)
    return;
  pthread_mutex_lock(&lock);
  viewers[index_in_table] = current;
  pthread_mutex_unlock(&lock);
}

void play_first(bool retried) {
  current.first = current.sample = elapsed_ms();
#ifdef __APPLE__
  current.last_write = current.first;
#endif
  play_event(PLAY_STARTED);
  if (retried)
    play_event(PLAY_RECOVERED);
  publish();
}

#ifdef __APPLE__
#ifdef GW_HANDOFF
void play_direct(const uint64_t stats[4]) {
  int64_t now = elapsed_ms();
  if (now > current.sample)
    current.rate = (stats[0] - current.bytes) * 8 / (now - current.sample);
  current.sample = now;
  current.bytes = stats[0];
  current.max_gap = stats[1];
  current.blocked = stats[2];
  current.max_write = stats[3];
  publish();
}
#endif
// No shared lock on the packet path. Publish a sample at most once a second.
void play_write(size_t bytes, int64_t before) {
  int64_t now = elapsed_ms();
  uint64_t gap = before - current.last_write;
  if (gap > current.max_gap)
    current.max_gap = gap;
  current.last_write = now;
  uint64_t wait = now - before;
  if (wait >= 20)
    current.blocked += wait;
  if (wait > current.max_write)
    current.max_write = wait;
  current.bytes += bytes;
  if (now - current.sample >= 1000) {
    current.rate = current.bytes * 8 / (now - current.sample);
    current.sample = now;
    current.bytes = 0;
    publish();
  }
}
#endif

void play_end(void) {
  current.ended = elapsed_ms();
  pthread_mutex_lock(&lock);
  if (index_in_table >= 0)
    viewers[index_in_table] = (Viewer){0};
  recent[head++ % 16] = current;
  pthread_mutex_unlock(&lock);
  index_in_table = -1;
}

static void row(FILE *f, const Viewer *v, const Catalog *list) {
  if (!*v->channel)
    return;
  const Channel *ch = lookup(list, v->channel);
  char name[768];
  xml_escape(ch ? ch->name : v->channel, name, sizeof name);
  int64_t end = v->ended ? v->ended : elapsed_ms();
  char stamp[16] = "—", when[16] = "—";
  struct tm tm;
  if (localtime_r(&v->requested, &tm))
    strftime(when, sizeof when, "%H:%M:%S", &tm);
  if (v->first)
    fmt(stamp, sizeof stamp, "%lld", (long long)(v->first - v->start));
  fprintf(f,
          "<tr><td>%s</td><td>%s</td><td>%s · IPv%d</td><td>%s</td><td>%s</td>"
          "<td>%lld</td>",
          when, name, v->replay ? "回看" : "直播", v->v6 ? 6 : 4,
          v->result == PLAY_REQUEST ? "等待首包" : labels[v->result], stamp,
          (long long)((end - v->start) / 1000));
#ifdef __APPLE__
  if (v->sample > v->first && end - v->sample < 3000)
    fprintf(f, "<td>%.2f</td>", v->rate / 1000.0);
  else
    fputs("<td>—</td>", f);
  fprintf(f, "<td>%llu</td><td>%llu / %llu</td>",
          (unsigned long long)v->max_gap, (unsigned long long)v->blocked,
          (unsigned long long)v->max_write);
#endif
  fputs("</tr>", f);
}

void dashboard(int fd) {
  int copy = dup(fd);
  FILE *f = copy < 0 ? NULL : fdopen(copy, "w");
  if (!f) {
    if (copy >= 0)
      close(copy);
    error_response(fd, 503);
    return;
  }
  pthread_mutex_lock(&mu);
  Health h = state;
  GuideReport g = guide_report;
  pthread_mutex_unlock(&mu);
  auth_health(&h);
  Catalog *list = catalog_acquire();
  bool flags[MAX_ROWS];
  int archive = archive_flags(list, flags);
  time_t hour = time(NULL) / 3600;
  unsigned totals[PLAY_EVENTS] = {0};
  Viewer history[16];
  pthread_mutex_lock(&lock);
  for (int i = 0; i < 24; i++)
    if (hour >= buckets[i].hour && hour - buckets[i].hour < 24)
      for (int j = 0; j < PLAY_EVENTS; j++)
        totals[j] += buckets[i].count[j];
  for (int i = 0; i < 16; i++)
    history[i] = recent[(head + 15 - i) % 16];
  pthread_mutex_unlock(&lock);

  fputs(
      "HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\n"
      "Content-Security-Policy: default-src 'none'; style-src 'unsafe-inline'; "
      "frame-ancestors 'none'\r\n"
      "Cache-Control: no-store\r\nConnection: close\r\n\r\n"
      "<!doctype html><html lang=zh-CN><meta charset=utf-8>"
      "<meta name=viewport content='width=device-width,initial-scale=1'>"
      "<meta http-equiv=refresh content=5><title>网关诊断</title>"
      "<style>body{font:15px/1.6 system-ui;color:#173045;background:#f3f6f8;"
      "max-width:1050px;margin:auto;padding:2vw}h1{font-size:26px}h2{font-size:"
      "18px;"
      "margin:24px 0 "
      "8px}section{overflow:auto;background:white;border-radius:10px}"
      "table{width:100%;border-collapse:collapse;white-space:nowrap}"
      "td,th{text-align:left;padding:8px 14px;border-bottom:1px solid #edf0f3}"
      "th,small{color:#576b79}b{color:#006d66}ul{list-style:none;display:grid;"
      "grid-template-columns:repeat(auto-fit,minmax(165px,1fr));gap:10px;"
      "padding:0 16px}"
      "li b{float:right;margin-right:12px}"
      ".auth-error{background:#fff0e8;color:#8a341a;padding:12px 16px;"
      "margin:16px 0;border-radius:8px}</style><h1>IPTV Gateway · "
      "播放诊断</h1>",
      f);
  const char *message = auth_error_message(&h);
  fprintf(f,
          "运行 %ld 分钟　鉴权 <b>%s</b>　心跳 %d　媒体 %s　频道 %d　回看 %d　"
          "播放 %d / %d <br><small>每 5 秒刷新 · %s</small>",
          (long)(time(NULL) - h.started) / 60,
          h.auth_ready ? "正常" : *message ? "失败" : "等待",
          h.auth_checks, h.media_up ? "正常" : "离线", h.channels, archive,
          h.active, cfg.clients,
          h.auth_ready && !strcmp(cfg.diagnostics, "lan") ? "本机和家庭网段可见"
                                                        : "仅本机可见");
  if (*message) {
    char escaped[6 * sizeof h.auth_error_tip];
    xml_escape(message, escaped, sizeof escaped);
    fprintf(f, "<p class=auth-error>%s　%s",
            h.auth_ready ? "会话续期失败，当前会话仍可用" : "鉴权失败", escaped);
    if (*h.auth_error_code)
      fprintf(f, "（平台错误码 %s）", h.auth_error_code);
    if (!strcmp(h.auth_error_code, "70116206"))
      fputs("<br>请核对 user.conf 中的 user_id 和 des_key。", f);
    fputs("</p>", f);
  }
  for (int past = 0; past < 2; past++) {
    fprintf(
        f,
        "<h2>%s</h2><section><table><tr><th>开始</th><th>频道</th><th>入口</th>"
        "<th>起播结果</th><th>首包 ms</th><th>持续 s</th>",
        past ? "最近结束的请求" : "正在播放");
#ifdef __APPLE__
    fputs("<th>发送 Mbps</th><th>最长等流 ms</th><th>慢写累计 / 最长 ms</th>",
          f);
#endif
    fputs("</tr>", f);
    int shown = 0;
    for (int i = 0; i < (past ? 16 : cfg.clients); i++) {
      pthread_mutex_lock(&lock);
      Viewer v = past ? history[i] : viewers[i];
      pthread_mutex_unlock(&lock);
      if (*v.channel) {
        row(f, &v, list);
        shown++;
      }
    }
    if (!shown)
      fputs("<tr><td colspan=9>暂无请求</td></tr>", f);
    fputs("</table></section>", f);
  }
  catalog_release(list);
#ifdef __APPLE__
  fputs("<small>发送速率取最近一段约 1 "
        "秒的采样。最长等流是上次写完到下一批数据可发送的最长间隔。慢写累计统计"
        "耗时至少 20 "
        "毫秒的写入。"
        "首包从收到播放请求算到网关发出首批视频。</small>",
        f);
#endif
  fputs("<h2>本小时和前 23 个小时</h2><section><ul>", f);
  for (int i = 0; i < PLAY_EVENTS; i++)
    fprintf(f, "<li>%s <b>%u</b></li>", labels[i], totals[i]);
  fprintf(f,
          "</ul></section><h2>节目单</h2><section><ul><li>节目数 <b>%d</b></li>"
          "<li>缺失频道日 <b>%d</b></li><li>未来未排期 <b>%d</b></li>"
          "<li>沿用频道日 <b>%d</b></li><li>异常保留 <b>%d</b></li>"
          "<li>平台请求 <b>%d</b></li><li>补采 <b>%d</b></li></ul></section>",
          h.programmes, g.missing, g.future, g.reused, g.fallback, g.requests,
          g.retries);
  if (g.missing)
    fprintf(f, "<p>缺失的频道和日期（首批）　%s</p>", g.gaps);
  fputs("</html>", f);
  fclose(f);
}
#endif
