// install.c - an app's installer payload (make release: build/install-<app>.elf). Writes the app's payload, app.json and optional icon.bc7
// into /data/fruitbasket/apps/<slug>/ (each to a temporary file, then renamed over the old one: an interrupted install
// leaves the old version whole), then starts a phone app through the ELF loader (the running one, if any, exits:
// the newest run of an app wins). phoned starts installed apps at its next start.
// Payload installers leave launch and update timing to phoned (kind/start/stop/running/update in app.json).
// An app's installer can carry a payload the app needs (app.mk INCLUDE_ELF / INCLUDE_JSON: INC_*): it's written first,
// into its own folder, and left to phoned like any payload.
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <stdbool.h>
#include <sys/stat.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include "proto.h"
#include "app_gen.h"
#include "install_gen.h"     // APP_ELF, APP_JSON, optional APP_ICON, INC_ELF + INC_JSON
#if __has_include("inc_gen.h")
#include "inc_gen.h"         // INC_SLUG (the payload goes in with the app: one popup, the app's)
#endif
#if defined(INC_ELF_SIZE) && !defined(INC_SLUG)
#error "an included payload needs inc_gen.h (sdk/tools/payload.py --prefix INC)"
#endif

#define DIR FB_APPS "/" APP_SLUG
#include "fbnotify.h"
static int put_in(const char *dir, const char *name, const uint8_t *b, size_t n) {
    char tmp[160], dst[160]; snprintf(tmp, sizeof tmp, "%s/.%s.tmp", dir, name); snprintf(dst, sizeof dst, "%s/%s", dir, name);
    FILE *f = fopen(tmp, "wb"); if (!f) return -1;
    int ok = fwrite(b, 1, n, f) == n; ok &= fflush(f) == 0; fsync(fileno(f)); ok &= fclose(f) == 0;
    if (!ok || rename(tmp, dst)) { unlink(tmp); return -1; }
    return 0;
}
static int put(const char *name, const uint8_t *b, size_t n) { return put_in(DIR, name, b, n); }
#ifndef APP_PAYLOAD
static int start(void) {
    int s = socket(AF_INET, SOCK_STREAM, 0); if (s < 0) return -1;
    struct sockaddr_in a; memset(&a, 0, sizeof a); a.sin_family = AF_INET; a.sin_port = htons(9021); a.sin_addr.s_addr = htonl(0x7f000001);
    int r = connect(s, (struct sockaddr *)&a, sizeof a) ? -1 : 0;
    for (size_t o = 0; !r && o < APP_ELF_SIZE; ) { ssize_t w = write(s, APP_ELF + o, APP_ELF_SIZE - o); if (w <= 0) r = -1; else o += w; }
    close(s); return r;
}
#endif
int main(void) {
    mkdir(FB_ROOT, 0777); mkdir(FB_APPS, 0777); mkdir(DIR, 0777);
    FILE *lg = fopen(DIR "/install.log", "a");
    int r = 0;
#ifdef INC_ELF_SIZE
    mkdir(FB_APPS "/" INC_SLUG, 0777);
    r = put_in(FB_APPS "/" INC_SLUG, "app.elf", INC_ELF, INC_ELF_SIZE) || put_in(FB_APPS "/" INC_SLUG, "app.json", INC_JSON, INC_JSON_SIZE);
#endif
    r = r || put("app.elf", APP_ELF, APP_ELF_SIZE) || put("app.json", APP_JSON, APP_JSON_SIZE);
#ifdef APP_ICON_SIZE
    r = r || put("icon.bc7", APP_ICON, APP_ICON_SIZE);
#endif
    char msg[160];
#ifdef APP_PAYLOAD
    snprintf(msg, sizeof msg, r ? "%s %s: install failed" : "%s %s installed; FruitBasket manages when it starts", APP_NAME, APP_VERSION);
#else
    int s = r ? -1 : start();
    snprintf(msg, sizeof msg, r ? "%s %s: install failed" : s ? "%s %s installed (not started: no ELF loader on 9021)" : "%s %s installed", APP_NAME, APP_VERSION);
#endif
    if (lg) { fprintf(lg, "%s (FruitBasket %s, %u bytes)\n", msg, FB_VERSION, (unsigned)APP_ELF_SIZE); fclose(lg); }
    fb_notify_send(msg);
    return r;
}
