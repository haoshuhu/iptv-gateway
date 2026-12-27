#include "gw.h"
#include <spawn.h>
extern char **environ;
static pid_t media_pid;
static time_t retry;
static void ready(int value) {
  pthread_mutex_lock(&mu);
  state.media_up = value;
  pthread_mutex_unlock(&mu);
}
int start_media(void) {
  char file[PATH_CAP];
  if (fmt(file, sizeof file, "%s/media.ini", cfg.runtime) < 0)
    return -1;
  FILE *f = fopen(file, "w");
  if (!f)
    return -1;
  fprintf(f,
          "[global]\nverbosity = %d\nmaxclients = %d\nworkers = "
          "%d\nbuffer-pool-max-size = %d\nudp-rcvbuf-size = "
          "%d\nrtsp-user-agent = %s\n",
          cfg.log_level, cfg.clients, cfg.workers, cfg.buffers, cfg.recv_buffer,
          cfg.stb_ua);
  if (*cfg.iptv_interface)
    fprintf(f, "upstream-interface = %s\n", cfg.iptv_interface);
  fprintf(f, "[bind]\n%s\n[services]\n", cfg.socket);
  if (fclose(f))
    return -1;
  char *args[] = {cfg.media, "--config", file, NULL};
  posix_spawnattr_t attr;
  posix_spawnattr_init(&attr);
  posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETPGROUP);
  posix_spawnattr_setpgroup(&attr, 0);
  pid_t pid;
  int rc = posix_spawn(&pid, cfg.media, NULL, &attr, args, environ);
  posix_spawnattr_destroy(&attr);
  if (rc)
    return -1;
  media_pid = pid;
  return 0;
}
int monitor_media(void) {
  if (media_pid > 0) {
    if (waitpid(media_pid, NULL, WNOHANG) == media_pid) {
      kill(-media_pid, SIGTERM);
      media_pid = 0;
      ready(0);
      retry = time(NULL) + 2;
      note("media process stopped, restarting");
    } else
      ready(!access(cfg.socket, F_OK));
  } else if (!stopping && time(NULL) >= retry) {
    retry = time(NULL) + 5;
    return start_media();
  }
  return 0;
}
void stop_media(void) {
  if (media_pid <= 0)
    return;
  kill(-media_pid, SIGTERM);
  for (int i = 0; i < 50; i++) {
    if (waitpid(media_pid, NULL, WNOHANG) == media_pid) {
      media_pid = 0;
      return;
    }
    usleep(50000);
  }
  kill(-media_pid, SIGKILL);
  waitpid(media_pid, NULL, 0);
  media_pid = 0;
}
