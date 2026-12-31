#pragma once
#include "gw.h"
enum auth_mode {
  AUTH_STARTING = 0,
  AUTH_AUTHENTICATING,
  AUTH_READY,
  AUTH_NET_ERROR,
  AUTH_REJECTED
};
void auth_start(void);
void auth_stop(void);
bool auth_ready(void);
bool auth_ever_ready(void);
// Zero while there is no usable session.
unsigned long auth_session_version(void);
time_t auth_replay_sample(unsigned long version);
void auth_health(Health *h);
int auth_des_selftest(void);
const char *auth_state_name(int state);
const char *auth_error_message(const Health *h);
int auth_platform_get(const char *path, char *out, size_t outcap, size_t *outlen);
#ifdef GW_TEST_AUTH
int auth_test_bypass(void);
#endif
