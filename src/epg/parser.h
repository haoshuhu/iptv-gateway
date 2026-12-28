#pragma once
#include "gw.h"
// Adapted from the project’s original epgbox JSON and XML helpers.
/* ------------------------------------------------------------- json tools */

static int hexval(int c) {
  if (c >= '0' && c <= '9')
    return c - '0';
  if (c >= 'a' && c <= 'f')
    return c - 'a' + 10;
  if (c >= 'A' && c <= 'F')
    return c - 'A' + 10;
  return 0;
}

/* p points at the opening quote; returns the position after the closing one */
static const char *json_skip_string(const char *p, const char *end) {
  p++;
  while (p < end) {
    if (*p == '\\') {
      p += 2;
      continue;
    }
    if (*p == '"')
      return p + 1;
    p++;
  }
  return end;
}

/* decode one JSON string into UTF-8, truncating on whole characters */
static inline const char *json_decode(const char *p, const char *end, char *out,
                               size_t outsz) {
  if (p >= end || *p != '"')
    return NULL;
  p++;
  size_t o = 0;
  int room = 1;
  while (p < end && *p != '"') {
    char u8[4];
    int n = 0;
    unsigned cp;
    if (*p == '\\') {
      if (p + 1 >= end)
        break;
      p++;
      switch (*p) {
      case 'n':
        u8[0] = '\n';
        n = 1;
        p++;
        break;
      case 't':
        u8[0] = '\t';
        n = 1;
        p++;
        break;
      case 'r':
        u8[0] = '\r';
        n = 1;
        p++;
        break;
      case 'b':
        u8[0] = '\b';
        n = 1;
        p++;
        break;
      case 'f':
        u8[0] = '\f';
        n = 1;
        p++;
        break;
      case '/':
        u8[0] = '/';
        n = 1;
        p++;
        break;
      case '\\':
        u8[0] = '\\';
        n = 1;
        p++;
        break;
      case '"':
        u8[0] = '"';
        n = 1;
        p++;
        break;
      case 'u':
        if (p + 5 > end)
          return NULL;
        cp = (unsigned)((hexval(p[1]) << 12) | (hexval(p[2]) << 8) |
                        (hexval(p[3]) << 4) | hexval(p[4]));
        p += 5;
        if (cp >= 0xD800 && cp <= 0xDBFF && p + 6 <= end && p[0] == '\\' &&
            p[1] == 'u') {
          unsigned lo = (unsigned)((hexval(p[2]) << 12) | (hexval(p[3]) << 8) |
                                   (hexval(p[4]) << 4) | hexval(p[5]));
          if (lo >= 0xDC00 && lo <= 0xDFFF) {
            cp = 0x10000u + ((cp - 0xD800u) << 10) + (lo - 0xDC00u);
            p += 6;
          }
        }
        if (cp < 0x80) {
          u8[0] = (char)cp;
          n = 1;
        } else if (cp < 0x800) {
          u8[0] = (char)(0xC0 | (cp >> 6));
          u8[1] = (char)(0x80 | (cp & 0x3F));
          n = 2;
        } else if (cp < 0x10000) {
          u8[0] = (char)(0xE0 | (cp >> 12));
          u8[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
          u8[2] = (char)(0x80 | (cp & 0x3F));
          n = 3;
        } else {
          u8[0] = (char)(0xF0 | (cp >> 18));
          u8[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
          u8[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
          u8[3] = (char)(0x80 | (cp & 0x3F));
          n = 4;
        }
        break;
      default:
        p++;
        continue;
      }
    } else {
      u8[0] = *p;
      n = 1;
      p++;
    }
    if (room && o + (size_t)n < outsz) {
      memcpy(out + o, u8, (size_t)n);
      o += (size_t)n;
    } else {
      room = 0;
    }
  }
  out[o] = 0;
  return p < end ? p + 1 : NULL;
}

/* value pointer for "key": inside [a,b), only at object level */
static inline const char *json_value(const char *a, const char *b, const char *key) {
  size_t kl = strlen(key);
  const char *p = a;
  while (p + kl + 4 < b) {
    if (*p != '"') {
      p++;
      continue;
    }
    /* a key starts after '{' or ',' */
    const char *q = p;
    const char *back = p;
    while (back > a &&
           (back[-1] == ' ' || back[-1] == '\t' || back[-1] == '\n'))
      back--;
    if (!(back == a || back[-1] == '{' || back[-1] == ',')) {
      p = json_skip_string(p, b);
      continue;
    }
    if (memcmp(q + 1, key, kl) == 0 && q[1 + kl] == '"') {
      const char *v = q + 2 + kl;
      while (v < b && (*v == ' ' || *v == '\t'))
        v++;
      if (v < b && *v == ':') {
        v++;
        while (v < b && (*v == ' ' || *v == '\t'))
          v++;
        return v;
      }
    }
    p = json_skip_string(p, b);
  }
  return NULL;
}

/* p at '{' -> pointer to the matching '}' (or NULL) */
static const char *json_object_end(const char *p, const char *end) __attribute__((unused));
static const char *json_object_end(const char *p, const char *end) {
  int depth = 0;
  while (p < end) {
    if (*p == '"') {
      p = json_skip_string(p, end);
      continue;
    }
    if (*p == '{') {
      depth++;
    } else if (*p == '}') {
      depth--;
      if (depth == 0)
        return p;
    }
    p++;
  }
  return NULL;
}

static inline void xml_escape(const char *src, char *dst, size_t dstsz) {
  size_t o = 0;
  for (const unsigned char *p = (const unsigned char *)src; *p; p++) {
    const char *rep = NULL;
    char one[2] = {(char)*p, 0};
    if (*p == '&')
      rep = "&amp;";
    else if (*p == '<')
      rep = "&lt;";
    else if (*p == '>')
      rep = "&gt;";
    else if (*p == '"')
      rep = "&quot;";
    else if (*p < 0x20)
      rep = " ";
    const char *s = rep ? rep : one;
    size_t l = strlen(s);
    if (o + l >= dstsz)
      break;
    memcpy(dst + o, s, l);
    o += l;
  }
  dst[o] = 0;
}
