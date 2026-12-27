#include "gw.h"
#include <sys/resource.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
static void halt(int sig) {
  (void)sig;
  stopping = 1;
}
static int media_path(void) {
  char exe[PATH_MAX], full[PATH_MAX];
#ifdef __APPLE__
  uint32_t n = sizeof exe;
  if (_NSGetExecutablePath(exe, &n))
    return -1;
#else
  ssize_t n = readlink("/proc/self/exe", exe, sizeof exe - 1);
  if (n < 0)
    return -1;
  exe[n] = 0;
#endif
  if (!realpath(exe, full))
    return -1;
  *strrchr(full, '/') = 0;
  if (fmt(cfg.media, sizeof cfg.media, "%s/rtp2httpd", full) < 0)
    return -1;
  return access(cfg.media, X_OK);
}
static int run(const char *cmd) {
  if (!strcmp(cmd, "stop") || !strcmp(cmd, "status") || !strcmp(cmd, "refresh"))
    return control_request(cmd);
  if (media_path()) {
    fprintf(stderr, "请检查媒体程序。\n");
    return -1;
  }
#ifdef GW_TEST_FEED
  if ((!builtin_mode() &&
       ((!*cfg.playlist && !*cfg.channels) || !*cfg.xmltv))) {
    fprintf(stderr, "请检查媒体程序。custom 模式需要频道源和 XMLTV。\n");
    return -1;
  }
#endif
  if (!strcmp(cmd, "check")) {
#ifdef GW_TEST_FEED
    const char *sources[] = {cfg.playlist, cfg.channels, cfg.xmltv};
    for (size_t i = 0; i < sizeof sources / sizeof sources[0]; i++)
      if (*sources[i] == '/' && access(sources[i], R_OK)) {
        fprintf(stderr, "无法读取配置中的本地文件。\n");
        return -1;
      }
#endif
    if (!strcmp(cfg.logo_mode, "direct"))
      puts("直连台标要求每台播放器能访问专网。");
    puts("挑战鉴权字段格式检查通过。本命令不联网，不证明账号已通过平台认证。");
    puts("启动后请用 status 查看 auth 状态；认证成功前不会开放两个播放端口。");
    puts("配置检查通过");
    return 0;
  }
  if (!strcmp(cmd, "start")) {
    int old = socket_local(cfg.control, false);
    if (old >= 0) {
      close(old);
      return -1;
    }
    pid_t pid = fork();
    if (pid < 0)
      return -1;
    if (pid > 0) {
      for (int i = 0; i < 80; i++) {
        if (waitpid(pid, NULL, WNOHANG) == pid)
          return -1;
        usleep(100000);
        int fd = socket_local(cfg.control, false);
        if (fd >= 0) {
          close(fd);
          return 0;
        }
      }
      return -1;
    }
    setsid();
    char path[PATH_CAP];
    fmt(path, sizeof path, "%s/gateway.log", cfg.runtime);
    int log = open(path, O_CREAT | O_WRONLY | O_APPEND | O_NOFOLLOW, 0600);
    if (log < 0)
      return -1;
    if (dup2(log, STDOUT_FILENO) < 0 || dup2(log, STDERR_FILENO) < 0)
      return -1;
    if (log > STDERR_FILENO)
      close(log);
    int in = open("/dev/null", O_RDONLY);
    if (in < 0 || dup2(in, STDIN_FILENO) < 0)
      return -1;
    if (in != STDIN_FILENO)
      close(in);
  } else if (strcmp(cmd, "run"))
    return -1;
  signal(SIGINT, halt);
  signal(SIGTERM, halt);
  struct rlimit lim;
  if (!getrlimit(RLIMIT_NOFILE, &lim) && lim.rlim_cur < (rlim_t)cfg.max_files) {
    lim.rlim_cur = lim.rlim_max < (rlim_t)cfg.max_files ? lim.rlim_max
                                                        : (rlim_t)cfg.max_files;
    if (setrlimit(RLIMIT_NOFILE, &lim))
      note("cannot raise descriptor limit");
  }
  return serve();
}
int main(int argc, char **argv) {
  umask(0077);
  if (argc == 2 && !strcmp(argv[1], "--version")) {
    puts("iptv-gateway " GW_VERSION);
    return 0;
  }
  signal(SIGPIPE, SIG_IGN);
  if ((argc != 2 && argc != 4) || (argc == 4 && strcmp(argv[2], "-C"))) {
    fprintf(stderr, "iptv-gateway init|check|run|start|stop|status|refresh [-C "
                    "/config/dir]\n");
    return 2;
  }
  char path[PATH_CAP];
  if (argc == 4) {
    if (fmt(path, sizeof path, "%s", argv[3]) < 0)
      return 2;
  } else {
#ifdef GW_ROUTER
    strcpy(path, "/etc/iptv-gateway");
#else
    if (!getenv("HOME") ||
        fmt(path, sizeof path, "%s/.config/iptv-gateway", getenv("HOME")) < 0)
      return 2;
#endif
  }
  if (!strcmp(argv[1], "init")) {
    if (init_config(path))
      return 1;
    printf("配置目录：%s\n", path);
    printf("请用 iptv-provision 抓包生成或填写本机 user.conf 的十一项资料，再执行 check。\n");
    printf("播放器访问令牌保存在本机 %s/viewer.token，权限 0600。\n", path);
    return 0;
  }
  if (configure(path)) {
    fprintf(stderr,
            "配置检查失败。请核对路径、文件权限 (0600)、模板版本和台标模式；"
            "公开假样本不能作为本机资料。\n");
    return 2;
  }
  int rc = run(argv[1]);
  if (rc)
    fprintf(stderr, "执行失败，请检查服务状态、监听端口和配置。\n");
  return rc ? 1 : 0;
}
