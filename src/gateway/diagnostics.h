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
void play_event(Event event);
void play_start(const char *no, bool v6, bool replay);
void play_first(bool retried);
void play_end(void);
void dashboard(int fd);
#ifdef __APPLE__
void play_write(size_t bytes, int64_t before);
#endif
