#pragma once
#include "gw.h"
typedef struct {
  const char *no, *name, *epg, *aliases, *multicast, *alt_nos, *group, *display,
      *picture;
} Station;
typedef struct {
  const char *index, *day, *picture, *collection, *epg_key, *name_key, *pic_key,
      *variant_key;
  const char *types[5];
  const Station *stations;
  size_t count;
} PlatformConfig;
extern const PlatformConfig platform;
#define PLATFORM_IMAGES 116
int parse_index(Catalog *c, const char *data, size_t len);
int configure_numbers(void);
const char *platform_replay_path(const char *no);
int platform_catalog(Catalog *dest, const Catalog *feed, bool online);
