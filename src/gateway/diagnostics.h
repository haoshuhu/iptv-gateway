#pragma once
#include "gw.h"

typedef enum {
  PLAY_REQUEST,
  PLAY_STARTED,
  PLAY_NO_DATA,
  PLAY_CLIENT_FULL,
  PLAY_UHD_FULL,
  PLAY_REPLAY_ERROR,
  PLAY_AUTH_WAIT,
  PLAY_MEDIA_ERROR,
  PLAY_CANCELLED,
  PLAY_INVALID_TS,
  PLAY_RETRY,
  PLAY_RECOVERED,
  PLAY_HTTP_FULL,
  PLAY_BAD_REQUEST,
  PLAY_EVENTS
} Event;
int64_t elapsed_ms(void);
bool diagnostics_allowed(bool v6, uint32_t peer, const char *headers,
                         bool temporary);
#ifdef GW_HEADLESS
#define play_event(event) ((void)0)
#define play_start(no, v6, replay) ((void)(replay))
#define play_first(retried) ((void)(retried))
#define play_end() ((void)0)
#define dashboard(fd) error_response(fd, 404)
#else
void play_event(Event event);
void play_start(const char *no, bool v6, bool replay);
void play_first(bool retried);
void play_end(void);
void dashboard(int fd);
#ifdef __APPLE__
void play_direct(const uint64_t stats[4]);
void play_write(size_t bytes, int64_t before);
#endif
#endif
