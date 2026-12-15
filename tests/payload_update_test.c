// payload_update_test.c - phoned replacing a running payload whose app.elf changed (host.c payload_update).
// payload_update_test.py puts host.c's functions in at the BODY marker. Mocks: the ELF loader, kill, the clock, the game.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
#include <utime.h>
#include <time.h>
/*@FBUTIL@*/
#include "sha256.h"
#define FB_APPS "tests/build/pu"
static int g_pid; static double g_now; static int sends, kills; static char lastlog[512];
#define L(...) (snprintf(lastlog, sizeof lastlog, __VA_ARGS__), printf("  log: %s\n", lastlog))
static double phone_now(void) { return g_now; }
static int elf_send(const char *p) { (void)p; sends++; return 0; }
static int fb_kill(const char *s) { (void)s; kills++; return 1; }
/*@LAUNCH@*/
/*@BODY@*/
static int notes; static char lastnote[3100];
int sceKernelSendNotificationRequest(int a, struct notify_req *r, size_t n, int b) { (void)a; (void)n; (void)b; notes++; snprintf(lastnote, sizeof lastnote, "%s", r->message); return 0; }
static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)
static char dir[256], elf[300];
static void write_elf(const char *body, long mtime) {
    FILE *f = fopen(elf, "w"); fputs(body, f); fclose(f);
    struct utimbuf u = {mtime, mtime}; utime(elf, &u);
}
int main(void) {
    const char *base = FB_APPS; system("rm -rf " FB_APPS); mkdir(base, 0777);
    snprintf(dir, sizeof dir, "%s/x", base); mkdir(dir, 0777); snprintf(elf, sizeof elf, "%s/app.elf", dir);
    struct launch l; memset(&l, 0, sizeof l);

    printf("unchanged: nothing\n");
    write_elf("build A", 1000); payload_started("x", elf);
    CHECK(!payload_update("x", "X", elf, "boot", "kill", "", "name x", 1, &l)); CHECK(!sends && !kills);

    printf("touched, same bytes: nothing, record refreshed\n");
    write_elf("build A", 1100); memset(&l, 0, sizeof l);
    CHECK(!payload_update("x", "X", elf, "boot", "kill", "", "name x", 1, &l)); CHECK(!sends && !kills);

    printf("changed while the game runs: waits\n");
    write_elf("build B", 1200); memset(&l, 0, sizeof l); g_pid = 77;
    CHECK(!payload_update("x", "X", elf, "boot", "kill", "", "name x", 1, &l)); CHECK(l.upd == UPD_GAME && !kills);
    CHECK(notes == 1 && !strcmp(lastnote, "X updated: close the game to finish the update"));
    CHECK(!payload_update("x", "X", elf, "boot", "kill", "", "name x", 1, &l)); CHECK(notes == 1);   // told once

    printf("game closed: kill, wait, send\n");
    g_pid = 0; g_now = 10;
    CHECK(payload_update("x", "X", elf, "boot", "kill", "", "name x", 1, &l)); CHECK(kills == 1 && l.upd == UPD_ENDING && !sends);
    g_now = 12; CHECK(payload_update("x", "X", elf, "boot", "kill", "", "name x", 1, &l)); CHECK(!sends);   // still running
    CHECK(payload_update("x", "X", elf, "boot", "kill", "", "name x", 0, &l)); CHECK(sends == 1 && l.upd == UPD_NONE);
    CHECK(!payload_update("x", "X", elf, "boot", "kill", "", "name x", 1, &l)); CHECK(sends == 1);   // the new one runs: nothing

    printf("takeover: just sent\n");
    write_elf("build C", 1300); sends = kills = 0;
    CHECK(payload_update("x", "X", elf, "boot", "kill", "takeover", "name x", 1, &l)); CHECK(sends == 1 && !kills);
    CHECK(!payload_update("x", "X", elf, "boot", "kill", "takeover", "name x", 1, &l)); CHECK(sends == 1);

    printf("clean: stop file, then game payload waits for the next game\n");
    write_elf("build D", 1400); sends = kills = 0;
    CHECK(payload_update("x", "X", elf, "game", "clean", "", "udp 1", 1, &l)); { char p[300]; snprintf(p, sizeof p, "%s/stop", dir); CHECK(!access(p, F_OK)); }
    CHECK(payload_update("x", "X", elf, "game", "clean", "", "udp 1", 0, &l)); CHECK(!sends && l.game == 0);
    { char p[300]; snprintf(p, sizeof p, "%s/stop", dir); CHECK(access(p, F_OK)); }

    printf("old copy never ends: stuck, no more tries\n");
    write_elf("build E", 1500); memset(&l, 0, sizeof l); g_now = 100; kills = 0;
    CHECK(payload_update("x", "X", elf, "boot", "kill", "", "name x", 1, &l));
    g_now = 125; CHECK(payload_update("x", "X", elf, "boot", "kill", "", "name x", 1, &l)); CHECK(l.upd == UPD_STUCK);
    CHECK(!payload_update("x", "X", elf, "boot", "kill", "", "name x", 1, &l)); CHECK(kills == 1);

    printf("no stop/update: left until a restart\n");
    write_elf("build F", 1600); memset(&l, 0, sizeof l); kills = sends = 0;
    CHECK(!payload_update("x", "X", elf, "boot", "", "", "name x", 1, &l)); CHECK(l.upd == UPD_NEVER && !kills && !sends);
    CHECK(notes == 1);   // (no notice for it)

    printf("live + clean, game running: stopped and sent again now\n");
    write_elf("build F2", 1700); memset(&l, 0, sizeof l); kills = sends = notes = 0; g_pid = 77; g_now = 200;
    CHECK(payload_update("x", "X", elf, "game", "clean", "live", "udp 1", 1, &l)); CHECK(l.upd == UPD_ENDING && !notes);
    CHECK(payload_update("x", "X", elf, "game", "clean", "live", "udp 1", 0, &l)); CHECK(l.upd == UPD_NONE && l.game == 0 && !sends);   // (payload_once sends it for this game)
    CHECK(strstr(lastlog, "starts now") != NULL);
    payload_started("x", elf);   // (payload_once sends it: the new build is recorded as started)
    CHECK(!payload_update("x", "X", elf, "game", "clean", "live", "udp 1", 1, &l)); CHECK(l.upd == UPD_NONE);   // the new one runs: not replaced again

    printf("live, no stop, game running: the new build takes over itself\n");
    write_elf("build F3", 1800); memset(&l, 0, sizeof l); sends = 0;
    CHECK(payload_update("x", "X", elf, "now", "", "live", "name x", 1, &l)); CHECK(sends == 1 && !kills && !notes);

    printf("takeover (not live), game running: waits\n");
    write_elf("build F4", 1900); memset(&l, 0, sizeof l); sends = 0;
    CHECK(!payload_update("x", "X", elf, "boot", "kill", "takeover", "name x", 1, &l)); CHECK(l.upd == UPD_GAME && !sends && notes == 1);
    g_pid = 0;

    printf("no started record (older phoned): app.elf newer than booted counts\n");
    { char p[300]; snprintf(p, sizeof p, "%s/started", dir); unlink(p); snprintf(p, sizeof p, "%s/booted", dir);
      FILE *f = fopen(p, "w"); fputs("1\n", f); fclose(f); struct utimbuf u = {2000, 2000}; utime(p, &u); }
    write_elf("build G", 1990); memset(&l, 0, sizeof l); kills = 0;
    CHECK(!payload_update("x", "X", elf, "boot", "kill", "", "name x", 1, &l)); CHECK(!kills);   // older than booted
    write_elf("build G", 2100); memset(&l, 0, sizeof l);
    CHECK(payload_update("x", "X", elf, "boot", "kill", "", "name x", 1, &l)); CHECK(kills == 1);

    printf("not running: carry on as usual\n");
    write_elf("build H", 2200); memset(&l, 0, sizeof l);
    CHECK(!payload_update("x", "X", elf, "boot", "kill", "", "name x", 0, &l));

    printf(fails ? "payload_update: %d failed\n" : "payload_update: all passed\n", fails);
    char cmd[300]; snprintf(cmd, sizeof cmd, "rm -rf %s", base); system(cmd);
    return fails != 0;
}
