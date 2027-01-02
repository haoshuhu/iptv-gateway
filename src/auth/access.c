#include "gw.h"
#ifdef __APPLE__
#include <net/if.h>
#include <netinet6/in6_var.h>
#include <sys/ioctl.h>
#endif

bool query(const char *q, const char *name, char *value, size_t len) {
  size_t k = strlen(name);
  *value = 0;
  for (; q && *q;) {
    const char *end = strchr(q, '&');
    size_t m = end ? (size_t)(end - q) : strlen(q);
    if (m > k && q[k] == '=' && !memcmp(q, name, k)) {
      size_t n = m - k - 1;
      if (n >= len)
        return false;
      memcpy(value, q + k + 1, n);
      value[n] = 0;
      return true;
    }
    q = end ? end + 1 : NULL;
  }
  return false;
}
Access playback_access(bool v6, uint32_t peer) {
  if (v6)
    return !strcmp(cfg.access6, "token") ? TOKEN : DIRECT;
  bool local = (peer >> 24) == 127 || (peer & cfg.mask) == cfg.network;
  if (!strcmp(cfg.access4, "wan_token"))
    return local ? LOCAL_DIRECT : TOKEN;
  if (!strcmp(cfg.access4, "lan") || !strcmp(cfg.access4, "lan_token")) {
    if (!local)
      return DENIED;
    return !strcmp(cfg.access4, "lan") ? DIRECT : TOKEN;
  }
  return !strcmp(cfg.access4, "token") ? TOKEN : DIRECT;
}
bool valid_token(const char *q) {
  char token[sizeof cfg.access_token];
  if (!query(q, "token", token, sizeof token) ||
      strlen(token) != strlen(cfg.access_token))
    return false;
  unsigned int diff = 0;
  for (size_t i = 0; cfg.access_token[i]; i++)
    diff |= (unsigned char)(cfg.access_token[i] ^ token[i]);
  return diff == 0;
}
static bool stable(struct ifaddrs *a) {
#ifdef __APPLE__
  struct in6_ifreq r = {0};
  if (fmt(r.ifr_name, sizeof r.ifr_name, "%s", a->ifa_name) < 0)
    return false;
  r.ifr_addr = *(struct sockaddr_in6 *)a->ifa_addr;
  int s = socket(AF_INET6, SOCK_DGRAM, 0);
  if (s < 0)
    return false;
  int rc = ioctl(s, SIOCGIFAFLAG_IN6, &r);
  close(s);
  return rc == 0 &&
         !(r.ifr_ifru.ifru_flags6 &
           (IN6_IFF_TEMPORARY | IN6_IFF_DEPRECATED | IN6_IFF_TENTATIVE));
#elif defined(__linux__)
  FILE *f = fopen("/proc/net/if_inet6", "r");
  if (!f)
    return false;
  char line[180], dev[64], ip[33], want[33];
  unsigned flags;
  bool ok = false;
  unsigned char *raw = ((struct sockaddr_in6 *)a->ifa_addr)->sin6_addr.s6_addr;
  for (int i = 0; i < 16; i++)
    snprintf(want + i * 2, 3, "%02x", raw[i]);
  while (fgets(line, sizeof line, f))
    if (sscanf(line, "%32s %*x %*x %*x %x %63s", ip, &flags, dev) == 3 &&
        !strcmp(dev, a->ifa_name) && !strcmp(ip, want)) {
      ok = !(flags & 0x61);
      break;
    }
  fclose(f);
  return ok;
#else
  (void)a;
  return false;
#endif
}
int origin(bool v6, Access access, char *out, size_t n) {
  const char *external = v6 ? cfg.public_base6 : cfg.public_base4;
  if (*external && access != LOCAL_DIRECT)
    return fmt(out, n, "%s", external);
  if (!v6)
    return fmt(out, n, "http://%s:%d", cfg.host4, cfg.port4);
  if (*cfg.host6)
    return fmt(out, n, "http://[%s]:%d", cfg.host6, cfg.port6);
  struct ifaddrs *all;
  if (getifaddrs(&all))
    return -1;
  struct in6_addr suffix = {0};
  bool filter = *cfg.suffix6;
  char temp[90];
  fmt(temp, sizeof temp, "%s%s",
      strstr(cfg.suffix6, "::") ? "" : "::", cfg.suffix6);
  if (filter && inet_pton(AF_INET6, temp, &suffix) != 1) {
    freeifaddrs(all);
    return -1;
  }
  int matches = 0;
  char host[INET6_ADDRSTRLEN] = {0};
  for (struct ifaddrs *a = all; a; a = a->ifa_next) {
    if (!a->ifa_addr || a->ifa_addr->sa_family != AF_INET6 ||
        (*cfg.interface && strcmp(a->ifa_name, cfg.interface)))
      continue;
    struct in6_addr *ip = &((struct sockaddr_in6 *)a->ifa_addr)->sin6_addr;
    if ((ip->s6_addr[0] & 0xe0) != 0x20 || !stable(a))
      continue;
    if (filter && memcmp(ip->s6_addr + 8, suffix.s6_addr + 8, 8))
      continue;
    if (!filter &&
        (!a->ifa_netmask ||
         memcmp(((struct sockaddr_in6 *)a->ifa_netmask)->sin6_addr.s6_addr,
                (unsigned char[16]){255, 255, 255, 255, 255, 255, 255, 255, 255,
                                    255, 255, 255, 255, 255, 255, 255},
                16)))
      continue;
    if (inet_ntop(AF_INET6, ip, host, sizeof host))
      matches++;
  }
  freeifaddrs(all);
  return matches == 1 ? fmt(out, n, "http://[%s]:%d", host, cfg.port6) : -1;
}
