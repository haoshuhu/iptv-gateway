#pragma once
#include "gw.h"
bool archive_probe_window(time_t now, char *start, size_t s, char *end, size_t e);
void archive_start(void);
void archive_stop(void);
bool archive_available(const Channel *ch);
int archive_stream_url(const Channel *ch, const char *q, char *url,
                       size_t len, time_t now);
int archive_flags(const Catalog *list, bool flags[MAX_ROWS]);
const char *operator_archive_status(void);
void archive_health(Health *h);
