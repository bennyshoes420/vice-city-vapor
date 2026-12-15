/* game_toast_host_test.c - game toasts: phoned's section (host.c "game toasts") against a fake game - its control block
 * (the feed block past the rows), the game's code at the sites phoned checks, the feed manager - and a fake always-on
 * hook that takes requests the way fs.asm does. Also fbcode.h's text cut. tests/game_toast_test.py puts host.c's section
 * in at @HOST@ and builds it with PDIR set to a scratch folder for the switch files. */
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include "proto.h"
#include "fbcode.h"

static int g_quiet = 1; static char g_lastlog[512];
static void L(const char *fmt, ...) { va_list ap; va_start(ap, fmt); vsnprintf(g_lastlog, sizeof g_lastlog, fmt, ap); va_end(ap); if (!g_quiet) printf("  log: %s\n", g_lastlog); }
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s (last log: %s)\n", __LINE__, #c, g_lastlog); fflush(stdout); _exit(1); } } while (0)

/* ---- the fake game ---- */
#define CTL 0x8073e000ull
#define HOST_ID 0x50484f4eu
#define NC_SETTLE_S 10
enum { H_NT, H_LOAD, H_EV, H_WK, H_PP };
static uint8_t ctl[0x2000], code[0x2000], mgrm[0x1500], mgrp[8];
#define CODE0 0x25cb000ull
#define MGRO  0xb38e960ull
static pid_t g_pid = 100; static uint64_t g_cr3 = 1; static int g_nt = 1, g_live = 1, g_nclive_on = 1, g_sock = -1, g_vmw = 1;
static unsigned g_hmask = 1u << H_PP; static double g_nclive = -100;
static int g_symsdone = 1, g_symsok = 1;
static uint8_t *mem(uint64_t a, size_t n) {
    if (a >= CTL && a + n <= CTL + sizeof ctl) return ctl + (a - CTL);
    if (a >= MGRO && a + n <= MGRO + sizeof mgrm) return mgrm + (a - MGRO);
    if (a >= 0xc71f9c0 && a + n <= 0xc71f9c0 + 8) return mgrp + (a - 0xc71f9c0);
    return NULL;
}
static int dr(uint64_t a, void *b, size_t n) { uint8_t *p = mem(a, n); if (!p) return -1; memcpy(b, p, n); return 0; }
static int dw(uint64_t a, const void *b, size_t n) { uint8_t *p = mem(a, n); if (!p) return -1; memcpy(p, b, n); return 0; }
static uint32_t rdw(uint64_t a) { uint32_t v = 0; dr(a, &v, 4); return v; }
static uint64_t rq(uint64_t a) { uint64_t v = 0; dr(a, &v, 8); return v; }
static int w32(uint64_t a, uint32_t v) { return dw(a, &v, 4); }
static int w64(uint64_t a, uint64_t v) { return dw(a, &v, 8); }
static int prw(uint64_t a, void *b, size_t n, int w) { if (w || a < CODE0 || a + n > CODE0 + sizeof code) return -1; memcpy(b, code + (a - CODE0), n); return 0; }
static int allz(const uint8_t *b, size_t n) { for (size_t i = 0; i < n; i++) if (b[i]) return 0; return 1; }
static int ctl_vm_writable(uint64_t a, size_t n) { (void)a; (void)n; return g_vmw; }
static int live(void) { return g_live; }
static int sym_matched(const char *name, uint64_t addr) { (void)name; (void)addr; return g_symsdone && g_symsok; }
static int sym_done(void) { return g_symsdone; }
static int g_icon_ok;   // the app "bird" has its home icon in the game
static int ot_icon(const char *slug, uint64_t *key, uint32_t *member) { if (g_icon_ok && !strcmp(slug, "bird")) { *key = 0x1234; *member = 0x56; return 1; } return 0; }
static int g_icons = 1;
static struct { int used, ready; char slug[24]; } A[PH_MAXAPPS];
static int g_coming;
static int ot_icon_pending(int k) { return A[k].used && (!A[k].ready || g_coming) && !g_icon_ok; }
static char *fb_slurp(const char *p, size_t m, size_t *n) { (void)p; (void)m; (void)n; return NULL; }
static struct ph_toastack g_ack; static int g_acks;   // the answers phoned sent
#define sendto fake_sendto
static ssize_t fake_sendto(int s, const void *b, size_t n, int f, const struct sockaddr *to, socklen_t tl) {
    (void)s; (void)f; (void)to; (void)tl; assert(n == sizeof g_ack); memcpy(&g_ack, b, n); g_acks++; return (ssize_t)n; }

/*@HOST@*/

#undef sendto
static struct sockaddr_in g_from;
static uint32_t g_tok = 77, g_id; static const char *g_as = "toasttest";   // the app asking
static int ask(double t, unsigned flags, const char *a, const char *b) {   // a new request; phoned's answer
    struct ph_toast q; memset(&q, 0, sizeof q); q.h.type = PH_TOAST; q.h.ver = PH_VER; q.h.len = sizeof q; q.h.token = g_tok; strcpy(q.h.slug, g_as);
    q.id = ++g_id; q.flags = flags; fb_toast_cut(q.text[0], a); fb_toast_cut(q.text[1], b);
    int n0 = g_acks; ft_request(&q, sizeof q, &g_from, t); CHECK(g_acks == n0 + 1 && g_ack.id == q.id && g_ack.h.token == q.h.token && g_ack.h.type == PH_TOASTACK);
    return g_ack.status;
}
static int hook(uint32_t res) {   // the always-on hook (fs.asm): takes a request, answers res; 1 if there was one
    if (rdw(FREQ) != 1) return 0;
    w32(FREQ, 2); w32(FRES, res); w32(FDONE, rdw(FDONE) + 1); w32(FREQ, 0); return 1;
}
static void touch(const char *f, int on) { char p[256]; snprintf(p, sizeof p, "%s/%s", PDIR, f); if (on) { FILE *fp = fopen(p, "w"); assert(fp); fclose(fp); } else unlink(p); }
static void game_reset(void) {   // the game as phoned finds it: zero block, its code, a set-up feed manager
    memset(ctl, 0, sizeof ctl); memset(code, 0xcc, sizeof code); memset(mgrm, 0, sizeof mgrm);
    for (size_t i = 0; i < sizeof FT_SITES / sizeof *FT_SITES; i++) memcpy(code + (FT_SITES[i].at - CODE0), FT_SITES[i].b, 16);
    uint64_t m = MGRO; memcpy(mgrp, &m, 8);
    uint32_t ring[3] = {32, 4, 4}; memcpy(mgrm + 0x1488, ring, 12);
    uint64_t p[2] = {0x1000, 0x2000}, f = 0x3000; memcpy(mgrm + 0x1498, p, 16); memcpy(mgrm + 0x14b8, &f, 8);
}

int main(void) {
    char *q = getenv("TOAST_TEST_VERBOSE"); if (q) g_quiet = 0;
    double t = 1000;
    touch("no_toasts", 1); game_reset();

    // ---- text cut (fbcode.h): at a whole UTF-8 character, NUL-padded ----
    char b[PH_TOASTLEN], src[400];
    memset(src, 'a', sizeof src); src[399] = 0; CHECK(fb_toast_cut(b, src) == 255 && b[255] == 0 && b[254] == 'a');
    memset(src, 'a', 254); memcpy(src + 254, "\xc3\xa9", 2); src[256] = 0;   // é across the end: cut before it
    CHECK(fb_toast_cut(b, src) == 254 && b[254] == 0);
    memset(src, 'a', 253); memcpy(src + 253, "\xc3\xa9", 2); src[255] = 0;   // é fits exactly
    CHECK(fb_toast_cut(b, src) == 255 && (unsigned char)b[254] == 0xa9);
    memset(src, 'a', 252); memcpy(src + 252, "\xe2\x82\xac\xe2\x82\xac", 6); src[258] = 0;   // € € : only the first fits
    CHECK(fb_toast_cut(b, src) == 255 && (unsigned char)b[254] == 0xac);
    memset(src, 'a', 253); memcpy(src + 253, "\xe2\x82\xac", 3); src[256] = 0;   // € across the end
    CHECK(fb_toast_cut(b, src) == 253);
    CHECK(fb_toast_cut(b, NULL) == 0 && fb_toast_cut(b, "") == 0 && b[0] == 0);
    CHECK(fb_toast_cut(b, "Hi") == 2 && !strcmp(b, "Hi"));

    // ---- turned off (phoned/no_toasts): no checks, no cap, nothing posted ----
    ft_tick(t); CHECK(!ft_cap() && g_ftok == 0);
    CHECK(ask(t, 0, "FruitBasket", "Hello") == PH_TOAST_OFF);
    ft_tick(t); CHECK(rdw(FREQ) == 0 && g_ft.st == FT_FREE && allz(ctl, sizeof ctl));   // (read only: the block is never written)

    // ---- on by default (no switch file): checks pass, the cap is on ----
    touch("no_toasts", 0);
    g_symsdone = 0; ft_tick(t += 1); CHECK(g_ftok == 0 && !ft_cap());   // (the address table not checked yet: asked again)
    g_symsdone = 1; ft_tick(t + 0.5); CHECK(g_ftok == 0);   // (once a second)
    ft_tick(t += 1); CHECK(g_ftok == 1 && ft_cap());
    touch("no_toasts", 1); CHECK(!ft_cap()); CHECK(ask(t, 0, "a", "b") == PH_TOAST_OFF); touch("no_toasts", 0);   // (the off switch wins)

    // ---- bad requests ----
    CHECK(ask(t, 0, "", "") == PH_TOAST_BAD);
    CHECK(ask(t, PH_TOAST_HELP, "", "body only") == PH_TOAST_BAD);
    { struct ph_toast s; memset(&s, 0, sizeof s); s.h.token = 5; s.id = 9; ft_request(&s, 40, &g_from, t); CHECK(g_ack.status == PH_TOAST_BAD); }

    // ---- one toast: taken at once, written once the game is in play, posted by the hook ----
    CHECK(ask(t, 0, "FruitBasket", "Hello from the phone") == PH_TOAST_OK);
    CHECK(g_ft.st == FT_WAIT_);
    { int n0 = g_acks; struct ph_toast s; memset(&s, 0, sizeof s); s.h.token = g_tok; s.id = g_id; strcpy(s.text[0], "x");   // asked again (UDP): the same one
      ft_request(&s, sizeof s, &g_from, t); CHECK(g_acks == n0 + 1 && g_ack.status == PH_TOAST_OK && g_ft.q.text[0][0] == 'F'); }
    CHECK(ask(t, 0, "Second", "one") == PH_TOAST_BUSY);   // one at a time
    ft_tick(t);
    CHECK(rdw(FREQ) == 1 && rdw(FKIND) == 12 && rdw(FCAT) == 0x33104e7c && rq(FMGR) == MGRO && rdw(FID) == HOST_ID);
    { uint32_t fd = rdw(FDUR); float f; memcpy(&f, &fd, 4); CHECK(f == 5.0f); }
    CHECK(!strcmp((char *)mem(FTXT, 1), "FruitBasket") && !strcmp((char *)mem(FTXT + 0x100, 1), "Hello from the phone"));
    CHECK(hook(41)); ft_tick(t + 0.01); CHECK(g_ft.st == FT_FREE && strstr(g_lastlog, "posted (id 41)"));
    CHECK(ask(t + 1, 0, "Too", "soon") == PH_TOAST_LIMITED);   // one per 2 s
    t += 2.1;

    // ---- a help text: kind 4, no category, its one text; duration from the request ----
    { struct ph_toast s; memset(&s, 0, sizeof s); s.h.token = g_tok; s.id = ++g_id; s.flags = PH_TOAST_HELP; s.duration_ms = 3000;
      strcpy(s.text[0], "Help"); strcpy(s.text[1], "not used"); ft_request(&s, sizeof s, &g_from, t); CHECK(g_ack.status == PH_TOAST_OK); }
    ft_tick(t); CHECK(rdw(FREQ) == 1 && rdw(FKIND) == 4 && rdw(FCAT) == 0 && !strcmp((char *)mem(FTXT, 1), "Help") && *(char *)mem(FTXT + 0x100, 1) == 0);
    { uint32_t fd = rdw(FDUR); float f; memcpy(&f, &fd, 4); CHECK(f == 3.0f); }
    CHECK(hook(0)); ft_tick(t); CHECK(g_ft.st == FT_FREE && strstr(g_lastlog, "refused"));   // (the game's feed said no: logged)
    t += 2.1;

    // ---- never during the game's start: not live, or live for less than NC_SETTLE_S ----
    g_live = 0; CHECK(ask(t, 0, "a", "b") == PH_TOAST_OK);
    for (int i = 0; i < 40; i++) { ft_tick(t + i * 0.1); CHECK(rdw(FREQ) == 0); }
    ft_tick(t + 5.1); CHECK(g_ft.st == FT_FREE && strstr(g_lastlog, "isn't in play"));   // dropped after FT_WAIT, never written
    g_live = 1; t += 6;
    g_nclive = t - 3; CHECK(ask(t, 0, "a", "b") == PH_TOAST_OK);
    ft_tick(t); CHECK(rdw(FREQ) == 0);
    g_nclive = t - 10; ft_tick(t + 0.1); CHECK(rdw(FREQ) == 1);   // settled: written
    CHECK(hook(42)); ft_tick(t + 0.2); CHECK(g_ft.st == FT_FREE);
    t += 2.1;

    // ---- not taken by the hook: withdrawn after FT_TAKE, then over after FT_SETTLE ----
    CHECK(ask(t, 0, "a", "b") == PH_TOAST_OK); ft_tick(t); CHECK(rdw(FREQ) == 1);
    ft_tick(t + 1); CHECK(rdw(FREQ) == 1);
    ft_tick(t + 2.1); CHECK(rdw(FREQ) == 0 && g_ft.st == FT_SETTLE_);
    CHECK(ask(t + 2.2, 0, "c", "d") == PH_TOAST_BUSY);   // (nothing new until it's settled)
    ft_tick(t + 2.3); CHECK(g_ft.st == FT_SETTLE_);
    ft_tick(t + 2.7); CHECK(g_ft.st == FT_FREE && strstr(g_lastlog, "didn't take it"));
    t += 3;
    // ... taken just as phoned withdrew it: it still counts
    CHECK(ask(t, 0, "a", "b") == PH_TOAST_OK); ft_tick(t);
    ft_tick(t + 2.1); CHECK(g_ft.st == FT_SETTLE_ && rdw(FREQ) == 0);   // (phoned read 1 and wrote 0, but the hook took it in between:)
    w32(FRES, 43); w32(FDONE, rdw(FDONE) + 1);                          // (it finishes it with FREQ already 0)
    ft_tick(t + 2.7); CHECK(g_ft.st == FT_FREE && strstr(g_lastlog, "posted (id 43)"));
    t += 3;
    // ... the hook is still running it at the deadline (2): phoned waits for it, withdraws nothing
    CHECK(ask(t, 0, "a", "b") == PH_TOAST_OK); ft_tick(t); w32(FREQ, 2);
    ft_tick(t + 2.1); CHECK(g_ft.st == FT_RUN && rdw(FREQ) == 2);
    w32(FRES, 45); w32(FDONE, rdw(FDONE) + 1); w32(FREQ, 0); ft_tick(t + 2.2); CHECK(g_ft.st == FT_FREE && strstr(g_lastlog, "posted (id 45)"));
    t += 3;

    // ---- the game changes (or goes) mid-request ----
    CHECK(ask(t, 0, "a", "b") == PH_TOAST_OK); g_pid = 101; ft_tick(t); CHECK(g_ft.st == FT_FREE && strstr(g_lastlog, "changed"));
    game_reset(); ft_tick(t); CHECK(g_ftok == 1);   // (the new game is checked again)
    t += 2.1;
    CHECK(ask(t, 0, "a", "b") == PH_TOAST_OK); g_pid = 0; ft_tick(t); CHECK(g_ft.st == FT_FREE && !ft_cap());
    CHECK(ask(t + 3, 0, "a", "b") == PH_TOAST_NOGAME);
    g_pid = 102; game_reset(); ft_tick(t); t += 2.1;
    g_hmask = 0; CHECK(ask(t, 0, "a", "b") == PH_TOAST_NOGAME && !ft_cap()); g_hmask = 1u << H_PP;   // (the always-on hook isn't on)

    // ---- fail safe: the game's code at a site isn't what phoned expects ----
    g_pid = 103; game_reset(); code[FT_SITES[3].at - CODE0 + 1] ^= 1; ft_tick(t);
    CHECK(g_ftok == -1 && !ft_cap() && strstr(g_lastlog, "differs"));
    CHECK(ask(t, 0, "a", "b") == PH_TOAST_OFF);
    ft_tick(t + 100); CHECK(rdw(FREQ) == 0 && g_ftok == -1);   // (for the rest of this game)
    // ... an address the table doesn't have for this game
    g_pid = 104; game_reset(); g_symsok = 0; ft_tick(t); CHECK(g_ftok == -1 && strstr(g_lastlog, "address table")); g_symsok = 1;
    // ... the manager isn't the static object yet: asked again, then off after a minute
    g_pid = 105; game_reset(); memset(mgrp, 0, 8); ft_tick(t); CHECK(g_ftok == 0);
    { uint64_t m = MGRO + 8; memcpy(mgrp, &m, 8); } ft_tick(t + 30); CHECK(g_ftok == 0); ft_tick(t + 61); CHECK(g_ftok == -1);
    // ... the ring isn't set up (capacity not a power of two)
    g_pid = 106; game_reset(); { uint32_t c = 33; memcpy(mgrm + 0x1488, &c, 4); } ft_tick(t); CHECK(g_ftok == 0); ft_tick(t + 61); CHECK(g_ftok == -1);
    // ... the feed block holds something else: nothing written there
    g_pid = 107; game_reset(); ft_tick(t); CHECK(g_ftok == 1); ctl[0x1850] = 1;
    t += 100; CHECK(ask(t, 0, "a", "b") == PH_TOAST_OK); ft_tick(t); CHECK(g_ft.st == FT_FREE && rdw(FREQ) == 0 && rdw(FID) == 0 && strstr(g_lastlog, "off this game"));
    CHECK(!ft_cap() && ask(t + 3, 0, "a", "b") == PH_TOAST_OFF);   // (refused for the rest of this game)
    // ... ours from an earlier phoned, with its request still in: dropped, ours goes in
    g_pid = 108; game_reset(); w32(FID, HOST_ID); w32(FREQ, 1); ctl[0x1900] = 'z'; ft_tick(t); t += 10;
    CHECK(ask(t, 0, "a", "b") == PH_TOAST_OK); ft_tick(t); CHECK(rdw(FREQ) == 1 && *(char *)mem(FTXT, 1) == 'a');
    CHECK(hook(44)); ft_tick(t); CHECK(g_ft.st == FT_FREE);

    // ---- a just-installed app's toast waits for its icon (up to FT_ICON_WAIT); the icon stays while the toast shows ----
    strcpy(A[0].slug, "bird"); A[0].used = 1; A[0].ready = 0; g_icon_ok = 0; g_as = "bird"; t += 10;
    CHECK(ask(t, 0, "Bird", "Installed") == PH_TOAST_OK); ft_tick(t); CHECK(rdw(FREQ) == 0 && g_ft.st == FT_WAIT_ && ft_holds("bird", t));   // its screen isn't in
    A[0].ready = 1; g_coming = 1; ft_tick(t + 1); CHECK(rdw(FREQ) == 0);   // its icon on its way
    g_icon_ok = 1; ft_tick(t + 2); CHECK(rdw(FREQ) == 1 && rq(FTXD) == 0x1234 && rdw(FTXN) == 0x56);
    CHECK(hook(45)); ft_tick(t + 2); CHECK(g_ft.st == FT_FREE && ft_holds("bird", t + 8) && !ft_holds("bird", t + 9.5) && !ft_holds("other", t + 3));
    // ... it never comes: FruitBasket's (none here) after FT_ICON_WAIT
    g_icon_ok = 0; t += 20;
    CHECK(ask(t, 0, "Bird", "Updated") == PH_TOAST_OK); ft_tick(t + 3); CHECK(rdw(FREQ) == 0);
    ft_tick(t + FT_ICON_WAIT + 0.5); CHECK(rdw(FREQ) == 1 && rq(FTXD) == 0); CHECK(hook(46)); ft_tick(t + 7); CHECK(g_ft.st == FT_FREE);
    // ... an app with its icon in: at once
    g_icon_ok = 1; t += 20; CHECK(ask(t, 0, "Bird", "Hi") == PH_TOAST_OK); ft_tick(t); CHECK(rdw(FREQ) == 1 && rq(FTXD) == 0x1234); CHECK(hook(47)); ft_tick(t);
    A[0].used = 0; g_coming = 0; g_as = "toasttest";

    // ---- turned off again while the game runs (cap and requests) ----
    touch("no_toasts", 1); CHECK(!ft_cap()); CHECK(ask(t + 5, 0, "a", "b") == PH_TOAST_OFF);
    printf("game toasts (phoned): ok\n");
    return 0;
}
