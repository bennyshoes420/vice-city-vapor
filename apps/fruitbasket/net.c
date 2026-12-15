// net.c - HTTP(S) GET on the console (libSceHttp + libSceSsl).
// A payload has no access to the system's root certificates: every server fails verification with "unknown CA"
// (verify error 0x20; measured). The SSL callback accepts that one error and no other (a wrong name, an expired
// certificate still fail). The connection is encrypted but the server isn't authenticated: downloads are checked
// against the SHA-256 in Packages. (sceHttpsDisableOption hangs; sceHttp2 has the same CA problem.)
#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include "net.h"

int sceNetInit(void);
int sceNetPoolCreate(const char *, int, int);
int sceSslInit(size_t);
int sceHttpInit(int, int, size_t);
int sceHttpCreateTemplate(int, const char *, int, int);
int sceHttpCreateConnectionWithURL(int, const char *, bool);
int sceHttpCreateRequestWithURL(int, int, const char *, uint64_t);
int sceHttpSendRequest(int, const void *, size_t);
int sceHttpGetStatusCode(int, int *);
int sceHttpReadData(int, void *, size_t);
int sceHttpDeleteRequest(int);
int sceHttpDeleteConnection(int);
int sceHttpsGetSslError(int, int *, uint32_t *);
int sceHttpsSetSslCallback(int, int (*)(int, unsigned int, void *const *, int, void *), void *);

#define VERIFY_UNKNOWN_CA 0x20
char net_why[96];
static int g_tmpl = -1;
static int ssl_cb(int ssl, unsigned int err, void *const *certs, int n, void *arg) {
    (void)ssl; (void)certs; (void)n; (void)arg;
    if (err & ~VERIFY_UNKNOWN_CA) snprintf(net_why, sizeof net_why, "certificate refused (verify error %x)", err);
    return err & ~VERIFY_UNKNOWN_CA ? -1 : 0;
}
static int net_init(void) {
    if (g_tmpl >= 0) return 0;
    int r = sceNetInit();
    int pool = sceNetPoolCreate("fruitbasket", 64 * 1024, 0);
    int ssl = pool < 0 ? -1 : sceSslInit(256 * 1024);
    int http = ssl < 0 ? -1 : sceHttpInit(pool, ssl, 256 * 1024);
    g_tmpl = http < 0 ? -1 : sceHttpCreateTemplate(http, "FruitBasket/" NET_AGENT, 2, 1);
    if (g_tmpl >= 0) sceHttpsSetSslCallback(g_tmpl, ssl_cb, NULL);
    else snprintf(net_why, sizeof net_why, "init: net %x pool %x ssl %x http %x tmpl %x", r, pool, ssl, http, g_tmpl);
    return g_tmpl < 0 ? -1 : 0;
}

int net_get(const char *url, uint8_t **out, size_t *n, size_t max, volatile uint32_t *got) {
    *out = NULL; *n = 0; net_why[0] = 0;
    if (net_init()) return NET_ESETUP;
    int c = sceHttpCreateConnectionWithURL(g_tmpl, url, true); if (c < 0) { snprintf(net_why, sizeof net_why, "connection %x", c); return NET_ESETUP; }
    int req = sceHttpCreateRequestWithURL(c, 0 /* GET */, url, 0);
    if (req < 0) { snprintf(net_why, sizeof net_why, "request %x", req); sceHttpDeleteConnection(c); return NET_ESETUP; }
    int status = 0, r = NET_ECONNECT, e = sceHttpSendRequest(req, NULL, 0);
    if (e) { int en = 0; uint32_t det = 0; sceHttpsGetSslError(req, &en, &det); if (!net_why[0]) snprintf(net_why, sizeof net_why, "send %x (ssl %x %x)", e, en, det); }
    else if ((e = sceHttpGetStatusCode(req, &status))) snprintf(net_why, sizeof net_why, "status %x", e);
    else if (status != 200) r = status;
    else {
        size_t cap = 64 * 1024, len = 0; uint8_t *b = malloc(cap); r = b ? 0 : NET_ETOOBIG;
        for (int k; !r && (k = sceHttpReadData(req, b + len, cap - len)) != 0; ) {
            if (k < 0) { snprintf(net_why, sizeof net_why, "read %x", k); r = NET_ECONNECT; break; }
            len += (size_t)k; if (got) *got = (uint32_t)len;
            if (len == cap) { if (cap >= max) { r = NET_ETOOBIG; break; } cap *= 2; uint8_t *nb = realloc(b, cap); if (!nb) r = NET_ETOOBIG; else b = nb; }
        }
        if (r) free(b); else { *out = b; *n = len; }
    }
    sceHttpDeleteRequest(req); sceHttpDeleteConnection(c);
    return r;
}
