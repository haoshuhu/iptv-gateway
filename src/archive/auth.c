/* Challenge login for the operator portal.  The protocol code is derived
 * from the local stbauth project; personal values live only in user.conf. */
#include "gw.h"
#include "archive/auth.h"
#include "archive/catchup.h"
#include "epg/parser.h"
#include <syslog.h>
#include <iconv.h>

#define SID_LEN 32
#define MAX_BODY (256 * 1024)
#define AUTH_EPG_HOST "10.2.36.20"
#define AUTH_EPG_PORT 33200
#define AUTH_PORTAL_HOST "61.240.8.81"
#define AUTH_PORTAL_PORT 8082
#define EPG_HEARTBEAT "/iptvepg/datasource/heartbeat.jsp?playingigmp="
#define AUTH_CHECK_SECS (15 * 60)
#define AUTH_ROTATE_SECS (24 * 3600)

static const char *auth_portal_host = AUTH_PORTAL_HOST;
static const char *auth_epg_host = AUTH_EPG_HOST;
static int auth_portal_port = AUTH_PORTAL_PORT;
static int auth_epg_port = AUTH_EPG_PORT;
static int auth_check_secs = AUTH_CHECK_SECS;
static int auth_rotate_secs = AUTH_ROTATE_SECS;
#ifdef GW_TEST_AUTH
static char auth_test_portal[80], auth_test_epg[80];
static void auth_test_endpoint(const char *name, const char *value,
                               char *store, const char **host, int *port)
{
    const char *colon;
    size_t n;
    if (!value || !*value)
        return;
    colon = strrchr(value, ':');
    if (!colon || colon == value || !colon[1])
        return;
    n = (size_t)(colon - value);
    if (n >= 80)
        return;
    memcpy(store, value, n);
    store[n] = 0;
    *host = store;
    *port = atoi(colon + 1);
    (void)name;
}
#endif


/* ---- DES and challenge generation ---- */
/* ====================================================================== DES */
/* Single-DES ECB + PKCS7.  Self-contained (no OpenSSL on the router).  Used by
 * dynamic auth; `des-test` verifies it against the NIST vector on any host. */

static const unsigned char des_pc1[56] = {
    57,49,41,33,25,17, 9, 1,58,50,42,34,26,18,10, 2,59,51,43,35,27,19,11, 3,
    60,52,44,36,63,55,47,39,31,23,15, 7,62,54,46,38,30,22,14, 6,61,53,45,37,
    29,21,13, 5,28,20,12, 4
};
static const unsigned char des_pc2[48] = {
    14,17,11,24, 1, 5, 3,28,15, 6,21,10,23,19,12, 4,26, 8,16, 7,27,20,13, 2,
    41,52,31,37,47,55,30,40,51,45,33,48,44,49,39,56,34,53,46,42,50,36,29,32
};
static const unsigned char des_shifts[16] = {1,1,2,2,2,2,2,2,1,2,2,2,2,2,2,1};
static const unsigned char des_e[48] = {
    32, 1, 2, 3, 4, 5, 4, 5, 6, 7, 8, 9, 8, 9,10,11,12,13,12,13,14,15,16,17,
    16,17,18,19,20,21,20,21,22,23,24,25,24,25,26,27,28,29,28,29,30,31,32, 1
};
static const unsigned char des_p[32] = {
    16, 7,20,21,29,12,28,17, 1,15,23,26, 5,18,31,10,
     2, 8,24,14,32,27, 3, 9,19,13,30, 6,22,11, 4,25
};
static const unsigned char des_ip[64] = {
    58,50,42,34,26,18,10, 2,60,52,44,36,28,20,12, 4,
    62,54,46,38,30,22,14, 6,64,56,48,40,32,24,16, 8,
    57,49,41,33,25,17, 9, 1,59,51,43,35,27,19,11, 3,
    61,53,45,37,29,21,13, 5,63,55,47,39,31,23,15, 7
};
static const unsigned char des_fp[64] = {
    40, 8,48,16,56,24,64,32,39, 7,47,15,55,23,63,31,
    38, 6,46,14,54,22,62,30,37, 5,45,13,53,21,61,29,
    36, 4,44,12,52,20,60,28,35, 3,43,11,51,19,59,27,
    34, 2,42,10,50,18,58,26,33, 1,41, 9,49,17,57,25
};
static const unsigned char des_s[8][64] = {
    {14, 4,13, 1, 2,15,11, 8, 3,10, 6,12, 5, 9, 0, 7,
      0,15, 7, 4,14, 2,13, 1,10, 6,12,11, 9, 5, 3, 8,
      4, 1,14, 8,13, 6, 2,11,15,12, 9, 7, 3,10, 5, 0,
     15,12, 8, 2, 4, 9, 1, 7, 5,11, 3,14,10, 0, 6,13},
    {15, 1, 8,14, 6,11, 3, 4, 9, 7, 2,13,12, 0, 5,10,
      3,13, 4, 7,15, 2, 8,14,12, 0, 1,10, 6, 9,11, 5,
      0,14, 7,11,10, 4,13, 1, 5, 8,12, 6, 9, 3, 2,15,
     13, 8,10, 1, 3,15, 4, 2,11, 6, 7,12, 0, 5,14, 9},
    {10, 0, 9,14, 6, 3,15, 5, 1,13,12, 7,11, 4, 2, 8,
     13, 7, 0, 9, 3, 4, 6,10, 2, 8, 5,14,12,11,15, 1,
     13, 6, 4, 9, 8,15, 3, 0,11, 1, 2,12, 5,10,14, 7,
      1,10,13, 0, 6, 9, 8, 7, 4,15,14, 3,11, 5, 2,12},
    { 7,13,14, 3, 0, 6, 9,10, 1, 2, 8, 5,11,12, 4,15,
     13, 8,11, 5, 6,15, 0, 3, 4, 7, 2,12, 1,10,14, 9,
     10, 6, 9, 0,12,11, 7,13,15, 1, 3,14, 5, 2, 8, 4,
      3,15, 0, 6,10, 1,13, 8, 9, 4, 5,11,12, 7, 2,14},
    { 2,12, 4, 1, 7,10,11, 6, 8, 5, 3,15,13, 0,14, 9,
     14,11, 2,12, 4, 7,13, 1, 5, 0,15,10, 3, 9, 8, 6,
      4, 2, 1,11,10,13, 7, 8,15, 9,12, 5, 6, 3, 0,14,
     11, 8,12, 7, 1,14, 2,13, 6,15, 0, 9,10, 4, 5, 3},
    {12, 1,10,15, 9, 2, 6, 8, 0,13, 3, 4,14, 7, 5,11,
     10,15, 4, 2, 7,12, 9, 5, 6, 1,13,14, 0,11, 3, 8,
      9,14,15, 5, 2, 8,12, 3, 7, 0, 4,10, 1,13,11, 6,
      4, 3, 2,12, 9, 5,15,10,11,14, 1, 7, 6, 0, 8,13},
    { 4,11, 2,14,15, 0, 8,13, 3,12, 9, 7, 5,10, 6, 1,
     13, 0,11, 7, 4, 9, 1,10,14, 3, 5,12, 2,15, 8, 6,
      1, 4,11,13,12, 3, 7,14,10,15, 6, 8, 0, 5, 9, 2,
      6,11,13, 8, 1, 4,10, 7, 9, 5, 0,15,14, 2, 3,12},
    {13, 2, 8, 4, 6,15,11, 1,10, 9, 3,14, 5, 0,12, 7,
      1,15,13, 8,10, 3, 7, 4,12, 5, 6,11, 0,14, 9, 2,
      7,11, 4, 1, 9,12,14, 2, 0, 6,10,13,15, 3, 5, 8,
      2, 1,14, 7, 4,10, 8,13,15,12, 9, 0, 3, 5, 6,11}
};

static void des_ks(const unsigned char key[8], uint64_t ks[16])
{
    unsigned char cd[56], t[28];
    int i, round, j;
    for (i = 0; i < 56; i++) {
        int b = des_pc1[i] - 1;
        cd[i] = (key[b >> 3] >> (7 - (b & 7))) & 1;
    }
    for (round = 0; round < 16; round++) {
        int s = des_shifts[round];
        for (j = 0; j < 28; j++)
            t[j] = cd[(j + s) % 28];
        for (j = 0; j < 28; j++)
            cd[j] = t[j];
        for (j = 0; j < 28; j++)
            t[j] = cd[28 + (j + s) % 28];
        for (j = 0; j < 28; j++)
            cd[28 + j] = t[j];
        uint64_t k = 0;
        for (j = 0; j < 48; j++) {
            int b = des_pc2[j] - 1;
            k = (k << 1) | cd[b];
        }
        ks[round] = k;
    }
}

static uint32_t des_f(uint32_t r, uint64_t k)
{
    unsigned char e[48];
    int i;
    for (i = 0; i < 48; i++) {
        int b = des_e[i] - 1;
        e[i] = (r >> (31 - b)) & 1;
    }
    uint64_t x = 0;
    for (i = 0; i < 48; i++)
        x = (x << 1) | e[i];
    x ^= k;
    uint32_t out = 0;
    for (i = 0; i < 8; i++) {
        int shift = 42 - 6 * i;
        int b6 = (int)((x >> shift) & 0x3f);
        int row = ((b6 >> 4) & 2) | (b6 & 1);
        int col = (b6 >> 1) & 0xf;
        out = (out << 4) | des_s[i][row * 16 + col];
    }
    uint32_t p = 0;
    for (i = 0; i < 32; i++) {
        int b = des_p[i] - 1;
        p = (p << 1) | ((out >> (31 - b)) & 1);
    }
    return p;
}

static void des_encrypt_block(const unsigned char key[8], const unsigned char in[8],
                              unsigned char out[8])
{
    uint64_t ks[16], pre;
    uint32_t l = 0, r = 0;
    unsigned char ip[64], fp[64];
    int i, round;
    des_ks(key, ks);
    for (i = 0; i < 64; i++) {
        int b = des_ip[i] - 1;
        ip[i] = (in[b >> 3] >> (7 - (b & 7))) & 1;
    }
    for (i = 0; i < 32; i++)
        l = (l << 1) | ip[i];
    for (i = 32; i < 64; i++)
        r = (r << 1) | ip[i];
    for (round = 0; round < 16; round++) {
        uint32_t t = r;
        r = l ^ des_f(r, ks[round]);
        l = t;
    }
    pre = ((uint64_t)r << 32) | l;
    for (i = 0; i < 64; i++) {
        int b = des_fp[i] - 1;
        fp[i] = (pre >> (63 - b)) & 1;
    }
    memset(out, 0, 8);
    for (i = 0; i < 64; i++)
        out[i >> 3] |= (unsigned char)(fp[i] << (7 - (i & 7)));
}

/* PKCS7-pad `in`, DES-ECB encrypt, emit uppercase hex (must fit 2*n+1). */
static void des_ecb_pkcs7_hex(const unsigned char key[8], const unsigned char *in,
                              size_t inlen, char *hex, size_t hexcap)
{
    static const char hx[] = "0123456789ABCDEF";
    size_t pad = 8 - (inlen % 8);
    size_t total = inlen + pad;
    unsigned char buf[512];
    if (total > sizeof(buf))
        return;
    memcpy(buf, in, inlen);
    memset(buf + inlen, (int)pad, pad);
    size_t o = 0;
    for (size_t i = 0; i < total; i += 8) {
        unsigned char blk[8];
        des_encrypt_block(key, buf + i, blk);
        for (int j = 0; j < 8 && o + 2 < hexcap; j++) {
            hex[o++] = hx[blk[j] >> 4];
            hex[o++] = hx[blk[j] & 15];
        }
    }
    hex[o] = 0;
}

static void gen_random8(char *out)
{
    static int seeded = 0;
    if (!seeded) {
        srand((unsigned)(time(NULL) ^ (unsigned long)getpid()));
        seeded = 1;
    }
    /* 8-digit decimal with no leading zero (matches the real STB's Random) */
    out[0] = (char)('1' + (rand() % 9));
    for (int i = 1; i < 8; i++)
        out[i] = (char)('0' + (rand() % 10));
    out[8] = 0;
}

static void mac_colon(const char *mac, char *out, size_t cap)
{
    char h[64];
    size_t k = 0, o = 0;
    for (const char *p = mac; *p && k < sizeof(h) - 1; p++) {
        char c = *p;
        if (c >= 'a' && c <= 'f')
            c = (char)(c - 'a' + 'A');
        if ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'F'))
            h[k++] = c;
    }
    h[k] = 0;
    for (size_t i = 0; i < k && o + 3 < cap; i += 2) {
        if (i)
            out[o++] = ':';
        out[o++] = h[i];
        if (i + 1 < k)
            out[o++] = h[i + 1];
    }
    out[o] = 0;
}

static int extract_challenge(const char *html, char *out, size_t cap)
{
    const char *p = strstr(html, "GetAuthInfo('");
    if (!p)
        return 0;
    p += strlen("GetAuthInfo('");
    size_t k = 0;
    while (*p && *p != '\'' && k + 1 < cap)
        out[k++] = *p++;
    out[k] = 0;
    return k > 0;
}

/* ---- HTTP and response parsing ---- */
struct resp {
    int status;
    char *body;
    size_t len;
    char cookie[256];
};

static int parse_url(const char *s, char *host, size_t hcap, int *port, char *path, size_t pcap)
{
    if (strncmp(s, "http://", 7) != 0)
        return -1;
    const char *p = s + 7;
    const char *slash = strchr(p, '/');
    const char *hend = slash ? slash : p + strlen(p);
    const char *colon = memchr(p, ':', (size_t)(hend - p));
    size_t hl = colon ? (size_t)(colon - p) : (size_t)(hend - p);
    if (hl == 0 || hl >= hcap)
        return -1;
    memcpy(host, p, hl);
    host[hl] = 0;
    *port = colon ? atoi(colon + 1) : 80;
    if (*port <= 0 || *port > 65535)
        return -1;
    const char *q = slash ? slash : "/";
    if (strlen(q) >= pcap)
        return -1;
    snprintf(path, pcap, "%s", q);
    return 0;
}

static void url_join(const char *base, const char *rel, char *out, size_t cap)
{
    if (strncmp(rel, "http://", 7) == 0) {
        snprintf(out, cap, "%s", rel);
        return;
    }
    char host[64], path[2048];
    int port = 80;
    if (parse_url(base, host, sizeof(host), &port, path, sizeof(path)) != 0) {
        snprintf(out, cap, "%s", rel);
        return;
    }
    if (rel[0] == '/') {
        snprintf(out, cap, "http://%s:%d%s", host, port, rel);
        return;
    }
    char dir[2048];
    snprintf(dir, sizeof(dir), "%s", path);
    char *q = strchr(dir, '?');
    if (q)
        *q = 0;
    char *last = strrchr(dir, '/');
    if (last)
        last[1] = 0;
    else
        snprintf(dir, sizeof(dir), "/");
    snprintf(out, cap, "http://%s:%d%s%s", host, port, dir, rel);
}

static void resp_free(struct resp *r)
{
    if (r->body) {
        volatile char *p = r->body;
        for (size_t i = 0; i < r->len; ++i)
            p[i] = 0;
    }
    free(r->body);
    r->body = NULL;
    r->len = 0;
    r->status = 0;
    volatile char *c = r->cookie;
    for (size_t i = 0; i < sizeof r->cookie; ++i)
        c[i] = 0;
}

static int connect_to(const char *host, int port)
{
    struct sockaddr_in sa;
    memset(&sa, 0, sizeof(sa));
    sa.sin_family = AF_INET;
    sa.sin_port = htons((uint16_t)port);
    if (inet_pton(AF_INET, host, &sa.sin_addr) != 1)
        return -1;
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0)
        return -1;
    if (bind_iptv_interface(fd)) {
        close(fd);
        return -1;
    }
    struct timeval tv = {10, 0};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
    if (connect(fd, (struct sockaddr *)&sa, sizeof(sa)) != 0) {
        close(fd);
        return -1;
    }
    return fd;
}

static int send_all(int fd, const char *buf, size_t len)
{
    size_t off = 0;
    while (off < len) {
        ssize_t n = send(fd, buf + off, len - off, MSG_NOSIGNAL);
        if (n <= 0)
            return -1;
        off += (size_t)n;
    }
    return 0;
}

static size_t header_content_length(const char *buf, size_t hlen)
{
    const char *p = buf;
    while ((size_t)(p - buf) < hlen) {
        const char *e = strstr(p, "\r\n");
        if (!e || (size_t)(e - buf) > hlen)
            e = buf + hlen;
        if (strncasecmp(p, "Content-Length:", 15) == 0) {
            const char *v = p + 15;
            while (*v == ' ' || *v == '\t')
                v++;
            return (size_t)strtoul(v, NULL, 10);
        }
        p = e + 2;
    }
    return 0;
}

/* returns 0 on transport success; status/body/cookie filled */
static int http_req(const char *host, int port, const char *method, const char *path,
                    const char *extra_headers, const char *cookie, const char *body,
                    struct resp *r)
{
    memset(r, 0, sizeof(*r));
    int fd = connect_to(host, port);
    if (fd < 0)
        return -1;
    size_t blen = body ? strlen(body) : 0;
    size_t cap = 4096 + (extra_headers ? strlen(extra_headers) : 0) +
                 (cookie ? strlen(cookie) : 0) + blen + strlen(path) + 512;
    char *req = malloc(cap);
    if (!req) {
        close(fd);
        return -1;
    }
    size_t n = 0;
    n += (size_t)snprintf(req + n, cap - n, "%s %s HTTP/1.1\r\nHost: %s", method, path, host);
    if (port != 80)
        n += (size_t)snprintf(req + n, cap - n, ":%d", port);
    n += (size_t)snprintf(req + n, cap - n, "\r\nConnection: close\r\n");
    if (extra_headers && *extra_headers) {
        n += (size_t)snprintf(req + n, cap - n, "%s", extra_headers);
        if (n < 2 || req[n - 2] != '\r' || req[n - 1] != '\n')
            n += (size_t)snprintf(req + n, cap - n, "\r\n");
    }
    if (cookie && *cookie)
        n += (size_t)snprintf(req + n, cap - n, "Cookie: JSESSIONID=%s\r\n", cookie);
    if (body)
        n += (size_t)snprintf(req + n, cap - n, "Content-Length: %zu\r\n", blen);
    n += (size_t)snprintf(req + n, cap - n, "\r\n");
    int ok = send_all(fd, req, n) == 0 && (!blen || send_all(fd, body, blen) == 0);
    free(req);
    if (!ok) {
        close(fd);
        return -1;
    }

    size_t cap2 = 8192, len = 0;
    char *buf = malloc(cap2);
    if (!buf) {
        close(fd);
        return -1;
    }
    for (;;) {
        if (len + 4096 + 1 > cap2) {
            size_t ncap = cap2 * 2;
            if (ncap > MAX_BODY)
                ncap = MAX_BODY;
            if (ncap <= cap2)
                break;
            char *nb = realloc(buf, ncap);
            if (!nb) {
                free(buf);
                close(fd);
                return -1;
            }
            buf = nb;
            cap2 = ncap;
        }
        ssize_t rlen = recv(fd, buf + len, cap2 - len - 1, 0);
        if (rlen <= 0)
            break;
        len += (size_t)rlen;
        char *he = strstr(buf, "\r\n\r\n");
        if (he && len > (size_t)(he - buf) + 4) {
            size_t hlen = (size_t)(he - buf);
            size_t cl = header_content_length(buf, hlen);
            if (cl && len >= hlen + 4 + cl)
                break;
        }
        if (len + 1 >= cap2)
            break;
    }
    close(fd);
    buf[len] = 0;

    int status = 0;
    if (sscanf(buf, "HTTP/%*s %d", &status) != 1) {
        free(buf);
        return -1;
    }
    r->status = status;
    char *he = strstr(buf, "\r\n\r\n");
    if (!he) {
        free(buf);
        return -1;
    }
    size_t hlen = (size_t)(he - buf);
    char *bp = he + 4;
    char *p = buf;
    while ((size_t)(p - buf) < hlen) {
        char *e = strstr(p, "\r\n");
        if (!e || (size_t)(e - buf) > hlen)
            e = buf + hlen;
        size_t ll = (size_t)(e - p);
        if (ll > 0 && strncasecmp(p, "Set-Cookie:", 11) == 0) {
            const char *c = p + 11;
            while (*c == ' ' || *c == '\t')
                c++;
            if (strncasecmp(c, "JSESSIONID=", 11) == 0) {
                c += 11;
                size_t k = 0;
                while (c < e && *c != ';' && *c != '\r' && *c != '\n' && k + 1 < sizeof(r->cookie))
                    r->cookie[k++] = *c++;
                r->cookie[k] = 0;
            }
        }
        p = e + 2;
    }
    size_t blen2 = len - (size_t)(bp - buf);
    r->body = malloc(blen2 + 1);
    if (!r->body) {
        free(buf);
        return -1;
    }
    memcpy(r->body, bp, blen2);
    r->body[blen2] = 0;
    r->len = blen2;
    free(buf);
    return 0;
}

static void html_amp(char *s)
{
    char *p = s;
    while ((p = strstr(p, "&amp;")) != NULL) {
        memmove(p + 1, p + 5, strlen(p + 5) + 1);
        p++;
    }
}

static int js_config(const char *html, const char *key, char *out, size_t cap)
{
    char pat[80];
    snprintf(pat, sizeof(pat), "jsSetConfig('%s','", key);
    const char *p = strstr(html, pat);
    if (!p)
        return 0;
    p += strlen(pat);
    size_t k = 0;
    while (*p && *p != '\'' && k + 1 < cap)
        out[k++] = *p++;
    out[k] = 0;
    return k > 0;
}

static int js_location(const char *html, char *out, size_t cap)
{
    const char *keys[2] = {"window.location", "document.location"};
    for (int i = 0; i < 2; i++) {
        const char *p = html;
        while ((p = strstr(p, keys[i])) != NULL) {
            const char *eq = strchr(p, '=');
            if (eq && (size_t)(eq - p) < 40) {
                const char *q = eq + 1;
                while (*q == ' ' || *q == '\t')
                    q++;
                if (*q == '\'' || *q == '"') {
                    char quote = *q++;
                    size_t k = 0;
                    while (*q && *q != quote && k + 1 < cap)
                        out[k++] = *q++;
                    out[k] = 0;
                    html_amp(out);
                    return k > 0;
                }
            }
            p++;
        }
    }
    return 0;
}

static int form_value(const char *s, const char *key, char *out, size_t cap)
{
    char pat[80];
    snprintf(pat, sizeof(pat), "%s=", key);
    const char *p = s;
    while ((p = strstr(p, pat)) != NULL) {
        if (p == s || p[-1] == '&' || p[-1] == '?' || p[-1] == '\n') {
            p += strlen(pat);
            size_t k = 0;
            while (*p && *p != '&' && *p != '\r' && *p != '\n' && k + 1 < cap)
                out[k++] = *p++;
            out[k] = 0;
            return k > 0;
        }
        p += strlen(pat);
    }
    return 0;
}

static void url_encode(const char *in, char *out, size_t cap)
{
    static const char hex[] = "0123456789ABCDEF";
    size_t o = 0;
    for (const unsigned char *p = (const unsigned char *)in; *p; p++) {
        unsigned char c = *p;
        if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            if (o + 1 < cap)
                out[o++] = (char)c;
        } else if (c == ' ') {
            if (o + 1 < cap)
                out[o++] = '+';
        } else {
            if (o + 3 < cap) {
                out[o++] = '%';
                out[o++] = hex[c >> 4];
                out[o++] = hex[c & 15];
            }
        }
    }
    if (cap)
        out[o < cap ? o : cap - 1] = 0;
}

static int sid_ok(const char *s)
{
    if (!s || strlen(s) != SID_LEN)
        return 0;
    for (int i = 0; i < SID_LEN; i++)
        if (!isxdigit((unsigned char)s[i]))
            return 0;
    return 1;
}


int auth_des_selftest(void)
{
    static const unsigned char key[8] = {0x13,0x34,0x57,0x79,0x9B,0xBC,0xDF,0xF1};
    static const unsigned char in[8] = {0x01,0x23,0x45,0x67,0x89,0xAB,0xCD,0xEF};
    static const unsigned char exp[8] = {0x85,0xE8,0x13,0x54,0x0F,0x0A,0xB4,0x05};
    unsigned char out[8];
    des_encrypt_block(key, in, out);
    return memcmp(out, exp, 8) == 0;
}

/* ---- challenge login -------------------------------------------------- */

static int last_net_error;

static void escape_time(const char *in, char *out, size_t cap)
{
    size_t o = 0;
    for (const char *p = in; *p && o + 4 < cap; p++) {
        if (*p == ':') {
            out[o++] = '%';
            out[o++] = '3';
            out[o++] = 'A';
        } else {
            out[o++] = *p;
        }
    }
    out[o] = 0;
}

static int stb_ua_header(char *out, size_t cap)
{
    int n = snprintf(out, cap, "User-Agent: %s\r\n", cfg.stb_ua);
    return n < 0 || (size_t)n >= cap ? -1 : 0;
}

static int stb_platform_headers(char *out, size_t cap)
{
    int n = snprintf(out, cap,
                     "User-Agent: %s\r\nReferer: http://10.3.6.14:4000/pub/resources/"
                     "broadcast-720/live/index.html\r\n",
                     cfg.stb_ua);
    return n < 0 || (size_t)n >= cap ? -1 : 0;
}

enum { TVOD_EMPTY = 2 };
static int tvod_probe(const char *sid, time_t now)
{
    if (!sid_ok(sid))
        return 0;
    char s1[32], s2[32], q1[64], q2[64];
    if (!archive_probe_window(now, s1, sizeof s1, s2, sizeof s2))
        return -1;
    escape_time(s1, q1, sizeof(q1));
    escape_time(s2, q2, sizeof(q2));
    char path[512];
    snprintf(path, sizeof(path),
             "/iptvepg/frame1030/TVOD_URLS.jsp?channelNum=1&startTime=%s&endTime=%s",
             q1, q2);
    char hdr[1024];
    if (stb_platform_headers(hdr, sizeof(hdr)) != 0)
        return -1;
    struct resp r;
    if (http_req(auth_epg_host, auth_epg_port, "GET", path, hdr, sid, NULL, &r) != 0) {
        last_net_error = 1;
        return -1;
    }
    int ok = 0;
    if (r.status >= 500 || r.status == 408 || r.status == 429) {
        last_net_error = 1;
        ok = -1;
    } else if (r.status == 200 && r.body && !strstr(r.body, "rebuildsession") &&
               !strstr(r.body, "SessionExpired")) {
        const char *end = r.body + r.len;
        const char *v = json_value(r.body, end, "playUrl");
        char url[1024];
        if (v && v < end && *v == '"' && json_decode(v, end, url, sizeof url) &&
            !strncmp(url, "rtsp://", 7))
            ok = 1;
        else {
            const char *data = trim(r.body);
            if (!*data || !strcmp(data, "[]") || !strcmp(data, "{}"))
                ok = TVOD_EMPTY;
            else
                note("operator login: replay response missing a valid URL");
        }
    } else if (r.status == 200) {
        note("operator login: replay session unavailable");
    } else {
        note("operator login: unexpected replay HTTP status");
    }
    resp_free(&r);
    return ok;
}

static int tvod_check(const char *sid, time_t *sample)
{
    *sample = time(NULL);
    int result = tvod_probe(sid, *sample);
    if (result == TVOD_EMPTY) {
        // Only an empty schedule may trigger one check of the preceding day.
        note("operator login: empty replay sample, checking previous day");
        *sample -= 86400;
        result = tvod_probe(sid, *sample);
        if (result == TVOD_EMPTY)
            note("operator login: both replay samples empty");
    }
    return result;
}

static int finish_login(const char *first_url, const char *first_body,
                        char *cookie, size_t ccap, char *sid, size_t scap,
                        char *token, size_t tcap, char *uid, size_t ucap)
{
    if (!js_config(first_body, "UserToken", token, tcap)) {
        note("operator login: missing portal token");
        return -1;
    }
    char url[2048];
    snprintf(url, sizeof(url), "%s", first_url);
    char *body = strdup(first_body);
    if (!body)
        return -1;
    char uah[600];
    if (stb_ua_header(uah, sizeof(uah)) != 0) {
        free(body);
        return -1;
    }
    form_value(first_body, "UserID", uid, ucap);
    form_value(first_body, "UserID", uid, ucap);
    for (int hop = 0; hop < 4; hop++) {
        char loc[2048];
        if (!js_location(body, loc, sizeof(loc)))
            break;
        char abs[2048];
        url_join(url, loc, abs, sizeof(abs));
        char host[64], path[2048];
        int port = 80;
        if (parse_url(abs, host, sizeof(host), &port, path, sizeof(path)) != 0)
            break;
        struct resp r;
        if (http_req(host, port, "GET", path, uah, cookie, NULL, &r) != 0) {
            last_net_error = 1;
            resp_free(&r);
            free(body);
            return -1;
        }
        if (r.cookie[0])
            snprintf(cookie, ccap, "%s", r.cookie);
        free(body);
        body = r.body;
        r.body = NULL;
        resp_free(&r);
        snprintf(url, sizeof(url), "%s", abs);
        form_value(abs, "UserID", uid, ucap);
        if (!body)
            break;
    }
    if (!uid[0]) {
        note("operator login: incomplete portal redirect");
        free(body);
        return -1;
    }
    char host[64], path[2048];
    int port = 80;
    if (parse_url(url, host, sizeof(host), &port, path, sizeof(path)) != 0) {
        free(body);
        return -1;
    }
    char easip[32];
    snprintf(easip, sizeof(easip), "%s", cfg.easip);
    char networkid[32];
    snprintf(networkid, sizeof(networkid), "%s", cfg.networkid);
    char etok[384], euid[384], estb[384], eeas[96], enet[96],
        estbtype[384];
    url_encode(token, etok, sizeof(etok));
    url_encode(uid, euid, sizeof(euid));
    url_encode(cfg.stbid, estb, sizeof(estb));
    url_encode(easip, eeas, sizeof(eeas));
    url_encode(networkid, enet, sizeof(enet));
    url_encode(cfg.stbtype, estbtype, sizeof(estbtype));
    char form[4096];
    int form_len =
        snprintf(form, sizeof(form),
                 "UserToken=%s&UserID=%s&STBID=%s&stbinfo=&prmid=&easip=%s"
                 "&networkid=%s&stbtype=%s&drmsupplier=",
                 etok, euid, estb, eeas, enet, estbtype);
    char hdr[4096];
    int hdr_len =
        snprintf(hdr, sizeof(hdr),
                 "Content-Type: application/x-www-form-urlencoded\r\n"
                 "Referer: %s\r\n%s",
                 url, uah);
    if (form_len < 0 || (size_t)form_len >= sizeof(form) || hdr_len < 0 ||
        (size_t)hdr_len >= sizeof(hdr)) {
        free(body);
        return -1;
    }
    struct resp r;
    if (http_req(host, port, "POST", "/iptvepg/function/funcportalauth.jsp",
                 hdr, cookie, form, &r) != 0) {
        last_net_error = 1;
        resp_free(&r);
        free(body);
        return -1;
    }
    if (r.cookie[0])
        snprintf(cookie, ccap, "%s", r.cookie);
    int st = r.status;
    resp_free(&r);
    free(body);
    if (st != 200 || strlen(cookie) != SID_LEN || scap < SID_LEN + 1) {
        note("operator login: invalid portal session response");
        return -1;
    }
    memcpy(sid, cookie, SID_LEN);
    sid[SID_LEN] = 0;
    return 0;
}

typedef struct {
    char code[17], tip[256];
} LoginError;

static bool convert_tip(char *bytes, size_t len, const char *encoding, LoginError *error)
{
    iconv_t cd = iconv_open("UTF-8", encoding);
    if (cd == (iconv_t)-1)
        return false;
    char *out = error->tip;
    size_t left = sizeof error->tip - 1;
    size_t rc = iconv(cd, &bytes, &len, &out, &left);
    iconv_close(cd);
    if (rc != 0 || len)
        return false;
    *out = 0;
    return true;
}

// The operator builds a JavaScript URL in fragments. Read only the literal
// tips parameter, without evaluating the script or copying its other fields.
static void extract_tip(const char *p, LoginError *error)
{
    char bytes[sizeof error->tip];
    size_t len = 0;
    while (*p && !strchr("&'\"", *p)) {
        if (len == sizeof bytes)
            return;
        unsigned char c = *p++;
        if (c == '%') {
            if (!isxdigit((unsigned char)p[0]) || !isxdigit((unsigned char)p[1]))
                return;
            c = (hexval(p[0]) << 4) | hexval(p[1]);
            p += 2;
        } else if (c == '+') {
            c = ' ';
        }
        if (c < 0x20 || c == 0x7f)
            return;
        bytes[len++] = c;
    }
    if (!len || !*p)
        return;
    if (!convert_tip(bytes, len, "UTF-8", error) &&
        !convert_tip(bytes, len, "GB18030", error))
        error->tip[0] = 0;
    if (strstr(error->tip, cfg.user_id) || strstr(error->tip, cfg.des_key) ||
        strstr(error->tip, cfg.stbid) || strstr(error->tip, cfg.access_token))
        error->tip[0] = 0;
}

static void extract_login_error(const char *body, LoginError *error)
{
    const char *prefix = "qrcodeerror.jsp?errorcode=";
    const char *p = strstr(body, prefix);
    if (!p)
        return;
    p += strlen(prefix);
    size_t len = strspn(p, "0123456789");
    if (!len || len >= sizeof error->code || !p[len] || !strchr("&'\"", p[len]))
        return;
    memcpy(error->code, p, len);
    error->code[len] = 0;
    const char *tips = strstr(p + len, "&tips=");
    if (tips)
        extract_tip(tips + 6, error);
}

static int try_auth_dynamic(char *sid, size_t scap, time_t *sample, LoginError *error)
{
    last_net_error = 0;
    char ue_uid[384], ue_stb[384], ue_type[384];
    url_encode(cfg.user_id, ue_uid, sizeof(ue_uid));
    url_encode(cfg.stbid, ue_stb, sizeof(ue_stb));
    url_encode(cfg.stbtype, ue_type, sizeof(ue_type));
    char gpath[2048];
    int gpath_len =
        snprintf(gpath, sizeof(gpath),
                 "/iptvepg/platform/getencrypttoken.jsp?UserID=%s&Action=Login"
                 "&TerminalFlag=1&TerminalOsType=0&STBID=%s&stbtype=%s",
                 ue_uid, ue_stb, ue_type);
    char ghdr[600];
    if (gpath_len < 0 || (size_t)gpath_len >= sizeof(gpath) ||
        stb_ua_header(ghdr, sizeof(ghdr)) != 0)
        return -1;
    struct resp gr;
    if (http_req(auth_portal_host, auth_portal_port, "GET", gpath, ghdr,
                 NULL, NULL, &gr) != 0) {
        last_net_error = 1;
        resp_free(&gr);
        return -1;
    }
    if (gr.status != 200) {
        note("operator login: challenge request failed");
        resp_free(&gr);
        return -1;
    }
    char challenge[64];
    if (!extract_challenge(gr.body, challenge, sizeof(challenge))) {
        note("operator login: missing challenge");
        resp_free(&gr);
        return -1;
    }
    resp_free(&gr);

    char rnd[9], mac[24], payload[512];
    gen_random8(rnd);
    mac_colon(cfg.mac, mac, sizeof(mac));
    snprintf(payload, sizeof(payload), "%s$%s$%s$%s$%s$%s$$CTC",
             rnd, challenge, cfg.user_id, cfg.stbid, cfg.lan_ip, mac);
    unsigned char key[8];
    memcpy(key, cfg.des_key, 8);
    char authenticator[520];
    des_ecb_pkcs7_hex(key, (const unsigned char *)payload, strlen(payload),
                      authenticator, sizeof(authenticator));

    char apath[512], ref[4096], body[2048], ahdr[8192];
    snprintf(apath, sizeof(apath),
             "/iptvepg/platform/auth.jsp?easip=%s&ipVersion=4&networkid=%s"
             "&serterminalno=%s", cfg.easip, cfg.networkid, cfg.serterminalno);
    snprintf(ref, sizeof(ref), "http://%s:%d%s", auth_portal_host,
             auth_portal_port, gpath);
    snprintf(body, sizeof(body), "UserID=%s&Authenticator=%s&StbIP=%s",
             cfg.user_id, authenticator, cfg.stb_ip);
    int ahdr_len =
        snprintf(ahdr, sizeof(ahdr),
                 "Content-Type: application/x-www-form-urlencoded\r\n"
                 "User-Agent: %s\r\nReferer: %s\r\nOrigin: http://%s:%d\r\n",
                 cfg.stb_ua, ref, auth_portal_host, auth_portal_port);
    if (ahdr_len < 0 || (size_t)ahdr_len >= sizeof(ahdr))
        return -1;
    struct resp ar;
    if (http_req(auth_epg_host, auth_epg_port, "POST", apath, ahdr, NULL, body,
                 &ar) != 0) {
        last_net_error = 1;
        resp_free(&ar);
        return -1;
    }
    if (ar.status != 200 || !strstr(ar.body, "AuthFinish")) {
        extract_login_error(ar.body, error);
        if (*error->code) {
            char event[320];
            snprintf(event, sizeof event, "operator login: errorcode=%s %s",
                     error->code, error->tip);
            note(event);
        } else {
            note("operator login: missing authentication confirmation");
        }
        resp_free(&ar);
        return -1;
    }
    char cookie[256], first_url[2048];
    snprintf(cookie, sizeof(cookie), "%s", ar.cookie);
    snprintf(first_url, sizeof(first_url), "http://%s:%d%s", auth_epg_host,
             auth_epg_port, apath);
    int rc = finish_login(first_url, ar.body, cookie, sizeof(cookie),
                          sid, scap, (char[128]){0}, 128, (char[64]){0}, 64);
    resp_free(&ar);
    if (rc != 0 || !sid_ok(sid))
        return -1;
    if (tvod_check(sid, sample) != 1) {
        note("operator login: replay probe failed");
        return -1;
    }
    return 0;
}

/* ---- independent session maintenance --------------------------------- */

static pthread_mutex_t auth_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t auth_cv;
static pthread_t auth_thread;
static int thread_started;
static _Atomic int auth_stopping;
static int auth_state = AUTH_STARTING;
static LoginError login_error;
static unsigned long auth_generation, session_version;
static int ever_ready;
static char active_sid[SID_LEN + 1];
static time_t sid_at, replay_sample;
static int checks_done;
#ifdef GW_TEST_AUTH
static int test_bypass;
static int test_fail_mode;
#endif


#define WAIT_MIN 1
static void auth_wait(time_t seconds, unsigned long generation)
{
    if (seconds < WAIT_MIN)
        seconds = WAIT_MIN;
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    ts.tv_sec += seconds;
    pthread_mutex_lock(&auth_mu);
    // auth_invalidate() bumps auth_generation and broadcasts. End this wait
    // on that change so the worker can re-authenticate immediately instead
    // of sleeping until the normal check interval expires.
    while (!auth_stopping && !stopping && auth_generation == generation) {
        if (pthread_cond_timedwait(&auth_cv, &auth_mu, &ts) == ETIMEDOUT)
            break;
    }
    pthread_mutex_unlock(&auth_mu);
}

static void set_auth_state(int st)
{
    pthread_mutex_lock(&auth_mu);
    if (auth_state != st) {
        auth_state = st;
        pthread_mutex_lock(&mu);
        state.auth_state = st;
        state.auth_since = (int)time(NULL);
        pthread_mutex_unlock(&mu);
    }
    pthread_mutex_unlock(&auth_mu);
}

static void store_sid(const char *sid, time_t sample)
{
    pthread_mutex_lock(&auth_mu);
    snprintf(active_sid, sizeof(active_sid), "%s", sid);
    sid_at = time(NULL);
    replay_sample = sample;
    auth_state = AUTH_READY;
    login_error = (LoginError){0};
    session_version++;
    ever_ready = 1;
    checks_done = 0;
    pthread_mutex_lock(&mu);
    state.auth_state = AUTH_READY;
    state.auth_ready = 1;
    state.auth_since = (int)sid_at;
    state.auth_checks = 0;
    pthread_mutex_unlock(&mu);
    pthread_mutex_unlock(&auth_mu);
}

static void drop_sid(int st, LoginError error)
{
    pthread_mutex_lock(&auth_mu);
    volatile char *p = active_sid;
    for (size_t i = 0; i < sizeof active_sid; ++i)
        p[i] = 0;
    sid_at = 0;
    auth_state = st;
    login_error = error;
    pthread_mutex_lock(&mu);
    state.auth_state = st;
    state.auth_ready = 0;
    state.auth_since = (int)time(NULL);
    pthread_mutex_unlock(&mu);
    pthread_mutex_unlock(&auth_mu);
}

static int login_attempt(void)
{
    char candidate[SID_LEN + 1];
    memset(candidate, 0, sizeof candidate);
    set_auth_state(AUTH_AUTHENTICATING);
    time_t sample;
    LoginError error = {0};
    int rc = try_auth_dynamic(candidate, sizeof candidate, &sample, &error);
    if (rc == 0) {
        store_sid(candidate, sample);
        memset(candidate, 0, sizeof candidate);
        return 0;
    }
    int net = last_net_error;
    drop_sid(net ? AUTH_NET_ERROR : AUTH_REJECTED, error);
    memset(candidate, 0, sizeof candidate);
    return net ? -1 : -2;
}

// Explicit expiry is handled by auth_platform_get. Transport errors and
// unfamiliar replies are not proof that a working session has expired.
static int epg_heartbeat(void)
{
    char body[2048];
    size_t len = 0;
    int rc = auth_platform_get(EPG_HEARTBEAT, body, sizeof body, &len);
    if (rc != 200 || len >= sizeof body)
        return rc == -2 || rc == -3 ? 0 : -1;
    const char *v = json_value(body, body + len, "returncode");
    if (!v || v >= body + len)
        return -1;
    if (*v == '0' && (v[1] == ',' || v[1] == '}' || isspace((unsigned char)v[1])))
        return 1;
    return !strncmp(v, "\"0\"", 3) ? 1 : -1;
}

static void *auth_worker(void *arg)
{
    (void)arg;
#ifdef GW_TEST_AUTH
    if (test_fail_mode) {
        drop_sid(test_fail_mode == 1 ? AUTH_NET_ERROR : AUTH_REJECTED, (LoginError){0});
        for (;;) {
            usleep(200000);
            if (stopping || auth_stopping)
                break;
        }
        return NULL;
    }
    if (test_bypass) {
        char fake[SID_LEN + 1];
        memset(fake, '0', SID_LEN);
        fake[SID_LEN] = 0;
        store_sid(fake, time(NULL));
        memset(fake, 0, sizeof fake);
        // The test bypass is only for the test binary and never performs a
        // portal request or exposes a transport into the production build.
        return NULL;
    }
#endif
    time_t heartbeat_due = 0, rotate_due = 0;
    while (!stopping && !auth_stopping) {
        pthread_mutex_lock(&auth_mu);
        int ready = auth_state == AUTH_READY && sid_ok(active_sid);
        unsigned long generation = auth_generation;
        pthread_mutex_unlock(&auth_mu);

        if (!ready) {
            int rc = login_attempt();
            if (rc == 0) {
                note("operator authentication ready");
                heartbeat_due = time(NULL) + auth_check_secs;
                rotate_due = time(NULL) + auth_rotate_secs;
            } else {
                note(rc == -1 ? "operator authentication network error, retrying"
                              : "operator authentication rejected, waiting");
                auth_wait(rc == -1 ? cfg.net_retry : cfg.operator_retry, generation);
            }
            continue;
        }

        time_t now = time(NULL);
        // Rotate first when both deadlines coincide. A heartbeat, even a
        // successful one, must never postpone the next scheduled signature.
        if (now >= rotate_due) {
            char candidate[SID_LEN + 1] = {0};
            time_t sample;
            LoginError error = {0};
            int rc = try_auth_dynamic(candidate, sizeof candidate, &sample, &error);
            if (rc == 0 && sid_ok(candidate)) {
                store_sid(candidate, sample);
                note("operator authentication renewed");
                heartbeat_due = time(NULL) + auth_check_secs;
                rotate_due = time(NULL) + auth_rotate_secs;
            } else {
                pthread_mutex_lock(&auth_mu);
                if (auth_generation == generation)
                    login_error = error;
                pthread_mutex_unlock(&auth_mu);
                note(last_net_error ? "operator session renewal network error, keeping current"
                                    : "operator session renewal rejected, keeping current");
                rotate_due = time(NULL) + (last_net_error ? cfg.net_retry : cfg.operator_retry);
            }
            memset(candidate, 0, sizeof candidate);
            continue;
        }
        if (now >= heartbeat_due) {
            int ok = epg_heartbeat();
            if (ok == 1) {
                pthread_mutex_lock(&auth_mu);
                if (auth_generation == generation)
                    checks_done++;
                pthread_mutex_unlock(&auth_mu);
            } else if (ok < 0) {
                note("EPG heartbeat failed, keeping session");
            }
            heartbeat_due = time(NULL) + (ok < 0 && cfg.net_retry < auth_check_secs
                                          ? cfg.net_retry : auth_check_secs);
            continue;
        }
        time_t due = heartbeat_due < rotate_due ? heartbeat_due : rotate_due;
        auth_wait(due - now, generation);
    }
    return NULL;
}

void auth_start(void)
{
    pthread_cond_init(&auth_cv, NULL);
#ifdef GW_TEST_AUTH
    auth_test_endpoint("portal", getenv("GW_TEST_AUTH_PORTAL"), auth_test_portal,
                       &auth_portal_host, &auth_portal_port);
    auth_test_endpoint("epg", getenv("GW_TEST_AUTH_EPG"), auth_test_epg,
                       &auth_epg_host, &auth_epg_port);
    const char *check = getenv("GW_TEST_AUTH_CHECK_SECONDS");
    const char *rotate = getenv("GW_TEST_AUTH_ROTATE_SECONDS");
    if (check && atoi(check) > 0)
        auth_check_secs = atoi(check);
    if (rotate && atoi(rotate) > 0)
        auth_rotate_secs = atoi(rotate);
    const char *bypass = getenv("GW_TEST_AUTH_BYPASS");
    if (bypass && !strcmp(bypass, "1"))
        test_bypass = 1;
    const char *fail = getenv("GW_TEST_AUTH_FAIL");
    if (fail && !strcmp(fail, "network"))
        test_fail_mode = 1;
    else if (fail && !strcmp(fail, "reject"))
        test_fail_mode = 2;
#endif
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 256 * 1024);
    if (!pthread_create(&auth_thread, &attr, auth_worker, NULL))
        thread_started = 1;
    pthread_attr_destroy(&attr);
}

void auth_stop(void)
{
    if (!thread_started)
        return;
    pthread_mutex_lock(&auth_mu);
    auth_stopping = 1;
    pthread_cond_broadcast(&auth_cv);
    pthread_mutex_unlock(&auth_mu);
    pthread_join(auth_thread, NULL);
    thread_started = 0;
}

static void auth_snapshot(int *st, int *ready, int *ever)
{
    pthread_mutex_lock(&auth_mu);
    *st = auth_state;
    *ready = auth_state == AUTH_READY && sid_ok(active_sid);
    *ever = ever_ready;
    pthread_mutex_unlock(&auth_mu);
}

bool auth_ready(void)
{
    int st, ready, ever;
    auth_snapshot(&st, &ready, &ever);
    return ready;
}

bool auth_ever_ready(void)
{
    int st, ready, ever;
    auth_snapshot(&st, &ready, &ever);
    return ever;
}

unsigned long auth_session_version(void)
{
    pthread_mutex_lock(&auth_mu);
    unsigned long version = auth_state == AUTH_READY ? session_version : 0;
    pthread_mutex_unlock(&auth_mu);
    return version;
}

time_t auth_replay_sample(unsigned long version)
{
    pthread_mutex_lock(&auth_mu);
    time_t sample = auth_state == AUTH_READY && version == session_version ? replay_sample : 0;
    pthread_mutex_unlock(&auth_mu);
    return sample;
}

static int auth_cookie(char *out, unsigned long *version)
{
    pthread_mutex_lock(&auth_mu);
    int ready = auth_state == AUTH_READY && sid_ok(active_sid);
    if (ready) {
        memcpy(out, active_sid, SID_LEN + 1);
        *version = session_version;
    }
    pthread_mutex_unlock(&auth_mu);
    return ready ? 0 : -1;
}

static void auth_invalidate(unsigned long version)
{
    int changed = 0;
    pthread_mutex_lock(&auth_mu);
    // A delayed rejection belongs only to the session used for that request.
    if (auth_state == AUTH_READY && version == session_version) {
        volatile char *p = active_sid;
        for (size_t i = 0; i < sizeof active_sid; ++i)
            p[i] = 0;
        sid_at = 0;
        auth_state = AUTH_AUTHENTICATING;
        auth_generation++;
        changed = 1;
        pthread_mutex_lock(&mu);
        state.auth_state = AUTH_AUTHENTICATING;
        state.auth_ready = 0;
        state.auth_since = (int)time(NULL);
        pthread_mutex_unlock(&mu);
        pthread_cond_broadcast(&auth_cv);
    }
    pthread_mutex_unlock(&auth_mu);
    if (changed)
        note("operator session invalidated; re-authenticating");
}

#ifdef GW_TEST_AUTH
int auth_test_bypass(void)
{
    return test_bypass;
}
#endif

const char *auth_state_name(int state)
{
    switch (state) {
    case AUTH_STARTING:
        return "starting";
    case AUTH_AUTHENTICATING:
        return "authenticating";
    case AUTH_READY:
        return "ready";
    case AUTH_NET_ERROR:
        return "network";
    case AUTH_REJECTED:
        return "rejected";
    default:
        return "unknown";
    }
}

void auth_health(Health *h)
{
    pthread_mutex_lock(&auth_mu);
    h->auth_state = auth_state;
    h->auth_ready = auth_state == AUTH_READY && sid_ok(active_sid);
    h->auth_checks = h->auth_ready ? checks_done : 0;
    memcpy(h->auth_error_code, login_error.code, sizeof h->auth_error_code);
    memcpy(h->auth_error_tip, login_error.tip, sizeof h->auth_error_tip);
    pthread_mutex_unlock(&auth_mu);
}

const char *auth_error_message(const Health *h)
{
    if (*h->auth_error_tip)
        return h->auth_error_tip;
    if (*h->auth_error_code)
        return "平台拒绝登录";
    if (h->auth_state == AUTH_NET_ERROR)
        return "鉴权请求网络异常，请检查 IPTV 专网连接";
    if (h->auth_state == AUTH_REJECTED)
        return "鉴权未通过，请查看日志确认失败步骤";
    return "";
}

/* Fetch a platform path with the current operator session.  The session is
 * never returned to callers.  A rejected session is invalidated so the
 * independent auth worker can renew it without any viewer request. */
int auth_platform_get(const char *path, char *out, size_t outcap, size_t *outlen)
{
    if (outlen)
        *outlen = 0;
    char sid[SID_LEN + 1];
    unsigned long version;
    if (auth_cookie(sid, &version) != 0)
        return -3;
    char hdr[1024];
    if ((!strcmp(path, EPG_HEARTBEAT)
             ? fmt(hdr, sizeof hdr, "User-Agent: %s\r\n", cfg.stb_ua)
             : stb_platform_headers(hdr, sizeof hdr)) < 0) {
        memset(sid, 0, sizeof(sid));
        return -1;
    }
    struct resp r;
    int rc = http_req(auth_epg_host, auth_epg_port, "GET", path, hdr, sid, NULL, &r);
    memset(sid, 0, sizeof(sid));
    if (rc != 0) {
        resp_free(&r);
        return -1;
    }
    int status = r.status;
    if (status == 401 || status == 403 ||
        (status >= 300 && status < 400) ||
        (r.body && (strstr(r.body, "rebuildsession") ||
                    strstr(r.body, "SessionExpired")))) {
        resp_free(&r);
        auth_invalidate(version);
        return -2;
    }
    if (status != 200 || !r.body) {
        resp_free(&r);
        return status ? status : -1;
    }
    if (outlen)
        *outlen = r.len < outcap ? r.len : outcap;
    if (out && outcap) {
        size_t n = r.len < outcap - 1 ? r.len : outcap - 1;
        memcpy(out, r.body, n);
        out[n] = 0;
    }
    resp_free(&r);
    return 200;
}
