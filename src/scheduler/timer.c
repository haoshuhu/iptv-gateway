#include "gw.h"
static unsigned generation, guide_generation;
static pthread_cond_t wake = PTHREAD_COND_INITIALIZER;
void request_guide_refresh(void) {
  pthread_mutex_lock(&mu);
  guide_generation++;
  pthread_cond_broadcast(&wake);
  pthread_mutex_unlock(&mu);
}
void request_refresh(void) {
  pthread_mutex_lock(&mu);
  generation++;
  guide_generation++;
  pthread_cond_broadcast(&wake);
  pthread_mutex_unlock(&mu);
}
int source_delay(int code) {
  if (code == 200)
    return cfg.refresh;
  return code == 401 || code == 403 ? cfg.operator_retry : cfg.net_retry;
}
time_t next_epg(time_t now) {
  struct tm t;
  localtime_r(&now, &t);
  t.tm_hour = cfg.epg_hour;
  t.tm_min = cfg.epg_minute;
  t.tm_sec = 0;
  time_t due = mktime(&t);
  if (due <= now) {
    t.tm_mday++;
    due = mktime(&t);
  }
  return due;
}
// Separate clocks: an unavailable guide never blocks catalogue or logo
// maintenance.
void *scheduler(void *arg) {
  bool guide = arg != NULL;
  time_t due = 0;
  unsigned handled = 0;
  bool first = true;
#ifdef GW_ROUTER
  int deferred = 0;
#endif
  if (guide) {
    pthread_mutex_lock(&mu);
    // A catalogue upgrade may add stations after today's scheduled refresh.
    time_t saved = builtin_mode() && (state.epg_channels != state.channels ||
                                      guide_report.missing)
                       ? 0
                       : state.epg_at;
    pthread_mutex_unlock(&mu);
    if (saved)
      due = next_epg(saved);
  }
  while (!stopping) {
    pthread_mutex_lock(&mu);
    unsigned requested = guide ? guide_generation : generation;
    int count = state.channels;
    bool wait_source =
        first && builtin_mode() && !state.source_fail && !state.synced;
    pthread_mutex_unlock(&mu);
    if (guide && (!count || wait_source)) {
      sleep(1);
      continue;
    }
    time_t now = time(NULL);
#ifdef __APPLE__
    if (guide && first && due > now && handled == requested) {
      first = false;
      guide_warm();
    }
#endif
#ifdef GW_ROUTER
    // Never delay first availability or manual refresh. Bound the deferral
    // so that a TV left on overnight cannot starve a daily guide update.
    pthread_mutex_lock(&mu);
    bool defer = guide && state.active_uhd && state.programmes;
    pthread_mutex_unlock(&mu);
    if (defer && due <= now && handled == requested && deferred < 300) {
      deferred++;
      sleep(1);
      continue;
    }
#endif
    if (due <= now || handled != requested) {
#ifdef GW_ROUTER
      deferred = 0;
#endif
      first = false;
      handled = requested;
      pthread_mutex_lock(&mu);
      if (guide)
        state.epg_busy = 1;
      else
        state.source_busy = 1;
      pthread_mutex_unlock(&mu);
      if (guide) {
        int rc = guide_build();
#ifdef __APPLE__
        if (!rc)
          guide_warm();
#endif
        pthread_mutex_lock(&mu);
        state.epg_busy = 0;
        state.epg_fail = rc ? state.epg_fail + 1 : 0;
        pthread_mutex_unlock(&mu);
        due = rc ? time(NULL) + cfg.epg_retry : next_epg(time(NULL));
        note(rc ? "guide refresh failed, keeping last snapshot"
                : "guide published");
      } else {
        int status = build_catalog(false);
        pthread_mutex_lock(&mu);
        state.source_busy = 0;
        state.source_fail = status == 200 ? 0 : status;
        pthread_mutex_unlock(&mu);
        due = time(NULL) + source_delay(status);
        note(status == 200 ? "playlist refreshed"
                           : "playlist unavailable, keeping last snapshot");
      }
    }
    pthread_mutex_lock(&mu);
    if (!stopping && (guide ? guide_generation : generation) == handled) {
      struct timespec until = {.tv_sec = due};
      pthread_cond_timedwait(&wake, &mu, &until);
    }
    pthread_mutex_unlock(&mu);
  }
  return NULL;
}
