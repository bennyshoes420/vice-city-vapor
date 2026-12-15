// client.c - the app side of FruitBasket: links with an app's app.c into the app's payload. Registers the app (name,
// icon, events, screen file) with the phone host (phoned) over UDP (proto.h), keeps it registered, sends its values and
// calls app_event() for its button events. See phone.h and docs/apps.md.
#include <stdint.h>
#include <limits.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <stdarg.h>
#include <time.h>
#include <stddef.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include "proto.h"
#include "audio_proto.h"
#include "phone.h"
#include "pad_input.h"
#include "fbcode.h"
#include "fbnotify.h"
#include "app_gen.h"
#ifndef APP_TAGGED
#define APP_TAGGED 0
#endif
#include "screen.h"
#include "pictures.h"

#define DIR FB_APPS "/" APP_SLUG
#ifndef APP_SINGLE
#define APP_SINGLE 0
#endif
#ifndef PHONE_TICK_S
#define PHONE_TICK_S 0.09   // app_tick period; an app may set it: CFLAGS += -DPHONE_TICK_S=0.04 (values go out once a tick)
#endif
#ifndef APP_REQ_HOST
#define APP_REQ_HOST -1
#endif
#ifndef PHONE_LIVE_PAGE
#define PHONE_LIVE_PAGE -1
#endif
#ifndef PHONE_LIVE_PAD
#define PHONE_LIVE_PAD 0
#endif
#ifndef PHONE_LIVE_OPTIONS
#define PHONE_LIVE_OPTIONS 0
#endif
#define LIVE_TICK_S 0.004
#define LIVE_PING_S 0.1
#define LIVE_VISIBLE_S 0.35
#define LIVE_RETRY_S 0.04
_Static_assert(sizeof APP_SLUG < 24 && sizeof APP_NAME < 48 && APP_NEVENTS <= PH_MAXEV_ALL && APP_NPICS <= PH_MAXPICS && APP_NPAGES <= PH_MAXPAGES, "app_gen.h limits");
_Static_assert(PHONE_INTS == PH_INTS && PHONE_TEXTS == PH_TEXTS, "phone.h / proto.h");
_Static_assert(PHONE_ROWS_MAX == PH_ROWS_MAX, "phone.h / proto.h");

#ifdef APP_ICON_GLYPH
_Static_assert(PHONE_LIVE_PAGE == -1 || APP_NPICS > 1, "the home icon cannot be the live picture");
#define APP_MUTABLE_PICS (APP_NPICS - 1)
#else
#define APP_MUTABLE_PICS APP_NPICS
#endif
_Static_assert(PHONE_LIVE_PAGE == -1 || (APP_SINGLE != 0 && APP_NPICS > 0 && PHONE_LIVE_PAGE >= 0 && PHONE_LIVE_PAGE < PH_VPAGES), "live pictures require a slot and a single-screen page");

#define FB_LOG_PATH DIR "/" APP_SLUG ".log"
#include "fblog.h"
#ifndef PHONE_REPEAT_S
#define PHONE_REPEAT_S 0.35
#endif
static int g_rep, g_rep_ev = -1; static double g_rep_t;
int phone_repeat(void) { return g_rep; }
static void note_repeat(int ev) { double t = phone_now(); g_rep = ev == g_rep_ev && t - g_rep_t < PHONE_REPEAT_S ? g_rep + 1 : 0; g_rep_ev = ev; g_rep_t = t; }
double phone_now(void) { struct timeval tv; gettimeofday(&tv, NULL); return tv.tv_sec + tv.tv_usec / 1e6; }
void phone_log(const char *fmt, ...) {
    va_list ap; va_start(ap, fmt); log_line(fmt, ap); va_end(ap);
}
#define L phone_log
int phone_notify(const char *message) {
    int status = fb_notify(message);
    if (status == FB_NOTIFY_LIMITED) L("notification dropped: one popup per 3 seconds");
    return status;
}
const char *phone_dir(void) { return DIR; }

// ---- settings ----
#define PREF_FILE DIR "/settings.txt"
static pthread_mutex_t pref_lock = PTHREAD_MUTEX_INITIALIZER;
static struct pref { char key[64], value[256]; } prefs[64];
static int nprefs, prefs_loaded;
static double prefs_due;

static struct pref *pref_find(const char *key) {
    for (int i = 0; i < nprefs; i++) if (!strcmp(prefs[i].key, key)) return &prefs[i];
    return NULL;
}
static int pref_put(const char *key, const char *value) {
    if (!*key || strpbrk(key, "=\r\n") || strlen(key) >= sizeof prefs[0].key ||
        strpbrk(value, "\r\n") || strlen(value) >= sizeof prefs[0].value) return -1;
    struct pref *p = pref_find(key);
    if (p && !strcmp(p->value, value)) return 0;
    if (!p) {
        if (nprefs == 64) return -1;
        p = &prefs[nprefs++]; strcpy(p->key, key);
    }
    strcpy(p->value, value); return 1;
}
static void prefs_load(void) {
    if (prefs_loaded) return;
    prefs_loaded = 1;
    FILE *f = fopen(PREF_FILE, "r"); if (!f) return;
    char line[sizeof(struct pref) + 3];
    while (fgets(line, sizeof line, f)) {
        if (!strchr(line, '\n') && !feof(f)) {
            int c; while ((c = fgetc(f)) != EOF && c != '\n') {}
            continue;
        }
        line[strcspn(line, "\r\n")] = 0;
        char *eq = strchr(line, '=');
        if (eq) { *eq = 0; pref_put(line, eq + 1); }
    }
    fclose(f);
}
void phone_pref_text(const char *key, char *buf, size_t n, const char *fallback) {
    pthread_mutex_lock(&pref_lock); prefs_load();
    struct pref *p = pref_find(key);
    snprintf(buf, n, "%s", p ? p->value : fallback);
    pthread_mutex_unlock(&pref_lock);
}
int phone_pref_int(const char *key, int fallback) {
    char buf[sizeof prefs[0].value], *end;
    phone_pref_text(key, buf, sizeof buf, "");
    long v = strtol(buf, &end, 10);
    return end == buf || *end || v < INT_MIN || v > INT_MAX ? fallback : (int)v;
}
int phone_pref_set_text(const char *key, const char *value) {
    pthread_mutex_lock(&pref_lock); prefs_load();
    int changed = pref_put(key, value);
    if (changed > 0) prefs_due = phone_now() + 0.5;
    pthread_mutex_unlock(&pref_lock);
    return changed < 0 ? -1 : 0;
}
int phone_pref_set_int(const char *key, int value) {
    char buf[16]; snprintf(buf, sizeof buf, "%d", value);
    return phone_pref_set_text(key, buf);
}
static int prefs_flush(double now, int force) {
    pthread_mutex_lock(&pref_lock);
    int ok = 1;
    if (prefs_due && (force || now >= prefs_due)) {
        char tmp[sizeof PREF_FILE + 32]; snprintf(tmp, sizeof tmp, PREF_FILE ".%d.tmp", (int)getpid());
        FILE *f = fopen(tmp, "w");
        ok = f != NULL;
        if (f) {
            for (int i = 0; ok && i < nprefs; i++) ok = fprintf(f, "%s=%s\n", prefs[i].key, prefs[i].value) >= 0;
            ok = ok && !fflush(f) && !fsync(fileno(f));
            if (fclose(f)) ok = 0;
            if (ok) ok = !rename(tmp, PREF_FILE);
            if (!ok) unlink(tmp);
        }
        prefs_due = ok ? 0 : now + 5;
    }
    pthread_mutex_unlock(&pref_lock);
    return ok ? 0 : -1;
}
int phone_pref_save(void) { return prefs_flush(phone_now(), 1); }

static int g_codest;
int phone_code_status(void) { return g_codest; }
uint64_t phone_code_alloc(const char *tag, uint32_t len, uint64_t near) {
    uint64_t at = fb_code_alloc(tag, len, near, &g_codest);
    if (at) phone_log("code space %s: %u bytes at %#lx", tag, len, (unsigned long)at); else phone_log("code space %s: none (%s)", tag, fb_code_err(g_codest));
    return at;
}
uint64_t phone_data_alloc(const char *tag, uint32_t len) {
    uint64_t at = fb_data_alloc(tag, len, &g_codest);
    if (at) phone_log("data space %s: %u bytes at %#lx", tag, len, (unsigned long)at); else phone_log("data space %s: none (%s)", tag, fb_code_err(g_codest));
    return at;
}
int phone_code_write(const char *tag, uint32_t off, const void *bytes, uint32_t n, const void *old) {
    g_codest = fb_code_write(tag, off, bytes, n, old);
    if (g_codest) phone_log("code space %s: writing %u bytes at +%#x: %s", tag, n, off, fb_code_err(g_codest));
    return g_codest;
}
int phone_rodata_write(const char *tag, uint64_t addr, const void *bytes, const void *old, uint32_t n) {
    g_codest = fb_rodata_write(tag, addr, bytes, old, n);
    if (g_codest) phone_log("rodata %s: %u bytes at %#lx: %s", tag, n, (unsigned long)addr, fb_code_err(g_codest));
    return g_codest;
}
int phone_hook_write(const char *tag, uint64_t site, const void *bytes, const void *old, uint32_t n) {
    g_codest = fb_hook_write(tag, site, bytes, old, n);
    if (g_codest) phone_log("hook site %s: %u bytes at %#lx: %s", tag, n, (unsigned long)site, fb_code_err(g_codest));
    return g_codest;
}
static int g_game, g_gameknown;   // the game process (the host's ack): PHONE_EV_GAME when it changes
int phone_game_pid(void) { return g_game; }
// ---- the game's memory and build (App(game=...): APP_GAME, requirement APP_REQ_GAME) ----
#ifndef APP_REQ_GAME
#define APP_REQ_GAME -1
#endif
static char g_gver[24]; static int g_gver_pid; static double g_gver_t;
static volatile int g_gsup = -1, g_gsup_pid;   // phone_game_supported() for game g_gsup_pid (set by game_tick only)
const char *phone_game_version(void) { return g_gver; }
int phone_game_supported(void) { int pid = g_game; return pid && pid == g_gsup_pid ? g_gsup : -1; }
static void game_tick(double t) {   // the version, once per game process (again every 5 s while unreadable)
    int pid = g_game;
    if (pid == g_gver_pid && (g_gver[0] || !pid || t - g_gver_t < 5)) return;
    int was = g_gver_pid; g_gver_pid = pid; g_gver_t = t;
    char v[sizeof g_gver] = "";
    if (pid && fb_game_version(v, sizeof v) && was != pid) L("game %d: version not readable", pid);
    else if (v[0] && was != pid) L("game %d: version %s", pid, v);
    memcpy(g_gver, v, sizeof v);
#ifdef APP_GAME
    g_gsup = !v[0] ? -1 : !strcmp(v, APP_GAME); g_gsup_pid = pid;
    if (g_gsup == 0 && was != pid) L("game %s isn't %s (App(game=...)): writes refused, the Needs screen shows", v, APP_GAME);
#endif
    if (APP_REQ_GAME >= 0) phone_require(APP_REQ_GAME, g_gsup != 0);   // (not known: the app as usual, writes refused)
}
int phone_game_read(uint64_t addr, void *buf, uint32_t n) { return fb_game_read(g_game, addr, buf, n); }
int phone_game_write(uint64_t addr, const void *buf, uint32_t n) {
#ifdef APP_GAME
    if (phone_game_supported() != 1) return g_game ? PHONE_GAME_WRONG : PHONE_GAME_GONE;   // another build, or not known
#endif
    return fb_game_write(g_game, addr, buf, n);
}
int phone_trigger(const char *name) {
    char p[160]; snprintf(p, sizeof p, DIR "/%s", name); struct stat st;
    if (stat(p, &st)) return 0; unlink(p); return 1;
}

static uint32_t g_caps; static int g_capsknown;   // (tentative: defined with the values below)
_Static_assert(PHONE_NATIVE_OK == PH_NATIVE_OK && PHONE_NATIVE_BUSY == PH_NATIVE_BUSY && PHONE_NATIVE_TIMEOUT == PH_NATIVE_TIMEOUT && PHONE_NATIVE_NOGAME == PH_NATIVE_NOGAME &&
               PHONE_NATIVE_BAD == PH_NATIVE_BAD && PHONE_NATIVE_OLDHOST == PH_NATIVE_OLDHOST && PHONE_NATIVE_WRONG_GAME > PH_NATIVE_NOHOST &&
               PHONE_NATIVE_ANY_TIME == PH_NATIVE_ANY_TIME && PHONE_NATIVE_WAIT(9) == PH_NATIVE_WAIT(9) && PHONE_NATIVE_SCRIPT(9) == PH_NATIVE_SCRIPT(9), "phone.h / proto.h");
static __thread int g_native_quiet;   // text input's status polls: their timeouts while the keyboard is up aren't errors
int phone_native(uint64_t fn, const uint64_t *args, int argc, uint64_t ret[3], unsigned flags) {   // (any thread: blocks it)
#ifdef APP_GAME
    if (phone_game_supported() != 1) return g_game ? PHONE_NATIVE_WRONG_GAME : PHONE_NATIVE_NOGAME;   // as phone_game_write
#endif
    if (!g_game || !g_capsknown) return PHONE_NATIVE_NOGAME;
    if (!(g_caps & PH_CAP_NATIVE)) return PHONE_NATIVE_OLDHOST;
    int st = fb_native_ex(APP_SLUG, fn, args, argc, ret, flags, 0, NULL, NULL);
    if (st == PH_NATIVE_NOHOST) st = PHONE_NATIVE_NOGAME;   // (phoned stopped)
    if (st && !(g_native_quiet && st == PHONE_NATIVE_TIMEOUT)) phone_log("native call %#lx: %s", (unsigned long)fn, fb_native_err(st));
    return st;
}

// ---- the game's own toasts (PH_TOAST): phoned says at once whether it has it (fbcode.h fb_toast_ex) ----
_Static_assert(PHONE_TOAST_LIMITED == -(PH_TOAST_LIMITED + 1) && PHONE_TOAST_BUSY == -(PH_TOAST_BUSY + 1) && PHONE_TOAST_OFF == -(PH_TOAST_OFF + 1) &&
               PHONE_TOAST_NOGAME == -(PH_TOAST_NOGAME + 1) && PHONE_TOAST_BAD == -(PH_TOAST_BAD + 1), "phone.h / proto.h");
int phone_toasts_supported(void) { return !!(g_caps & PH_CAP_TOAST); }
static int toast_status(int st) {   // fb_toast_ex's answer -> PHONE_TOAST_*
    if (st == PH_TOAST_OK) return 0;
    if (st > 0 && st <= PH_TOAST_BAD) return -(st + 1);
    return st == FB_TOAST_OLDHOST ? PHONE_TOAST_OFF : PHONE_TOAST_NOHOST;
}
static int toast_send(unsigned flags, const char *a, const char *b) {
    if ((!a || !*a) && (!b || !*b)) return PHONE_TOAST_BAD;
    if (!g_capsknown || !(g_caps & PH_CAP_TOAST)) return PHONE_TOAST_OFF;
    int st = toast_status(fb_toast_ex(APP_SLUG, flags, a, b, 0));
    if (st) L("game %s not shown: %s", flags & PH_TOAST_HELP ? "help text" : "toast", st == PHONE_TOAST_LIMITED ? "one per 2 seconds" :
              st == PHONE_TOAST_BUSY ? "another one is on its way" : st == PHONE_TOAST_OFF ? "off in phoned" : st == PHONE_TOAST_NOGAME ? "no game" : "phoned didn't answer");
    return st;
}
int phone_toast(const char *title, const char *body) { return toast_send(0, title, body); }
int phone_help_text(const char *text) { return text && *text ? toast_send(PH_TOAST_HELP, text, NULL) : PHONE_TOAST_BAD; }

uint64_t phone_sym(const char *name) { return g_game ? fb_sym(g_game, name) : 0; }   // (fbgame.h; any thread)
int phone_syms_ready(void) { return g_game && fb_syms_ready(g_game); }

// ---- values: the latest of each, sent when changed (and all again after a (re)registration) ----
static int32_t g_iv[PHONE_INTS]; static uint8_t g_idirty[PHONE_INTS];
static char g_tv[PHONE_TEXTS][PH_TEXTLEN]; static uint8_t g_tdirty[PHONE_TEXTS];
static int32_t g_hotkey = -1; static uint8_t g_hdirty;
void phone_card_hotkey(int on) { if (g_hotkey == !!on) return; g_hotkey = !!on; g_hdirty = 1; }
static int32_t g_cshow = -1; static uint8_t g_cdirty;
static int32_t g_page = -1; static uint8_t g_pdirty;
void phone_page(int n) { if (n < 0 || n >= PH_VPAGES) return; g_page = n; g_pdirty = 1; }   // (sent once: the host moves on from there)
static uint32_t g_caps; static int g_capsknown;
static int g_evs;   // events delivered since the last app_tick
uint32_t phone_host_caps(void) { return g_caps; }
void phone_card_show(int on) { if (g_cshow == !!on) return; g_cshow = !!on; g_cdirty = 1; }
void phone_int(int i, int32_t v) { if (i < 0 || i >= PHONE_INTS || g_iv[i] == v) return; g_iv[i] = v; g_idirty[i] = 1; }
void phone_text(int i, const char *s) {
    if (i < 0 || i >= PHONE_TEXTS) return;
    char b[PH_TEXTLEN]; memset(b, 0, sizeof b); size_t n = strlen(s);
    if (n > sizeof b - 1) { n = sizeof b - 1; while (n && ((uint8_t)s[n] & 0xc0) == 0x80) n--; }   // cut at a character
    memcpy(b, s, n);
    if (!memcmp(b, g_tv[i], sizeof b)) return; memcpy(g_tv[i], b, sizeof b); g_tdirty[i] = 1;
}
static int g_reg, g_live, g_focused, g_shown, g_screen_ok; static uint32_t g_token, g_app_id;
// ---- list rows (ui.list_view): the latest of each row, sent when changed once the host has PH_CAP_ROWS ----
static struct { int32_t icon, value; char text[2][PH_ROWTEXT]; uint8_t set, dirty; } g_lrow[PH_ROWS_MAX];
static uint32_t g_lcount, g_lfseq; static int32_t g_lfocus = -1; static uint8_t g_ldirty = 1;
static void cut(char *b, size_t n, const char *s) {   // s into b (n bytes with the NUL), cut at a character boundary
    size_t k = s ? strlen(s) : 0; memset(b, 0, n);
    if (k > n - 1) { k = n - 1; while (k && ((uint8_t)s[k] & 0xc0) == 0x80) k--; }
    if (k) memcpy(b, s, k);
}
void phone_list_count(int list, int count) {
    if (list || count < 0) return; if (count > PH_ROWS_MAX) count = PH_ROWS_MAX;
    if ((uint32_t)count != g_lcount) { g_lcount = (uint32_t)count; g_ldirty = 1; }
}
void phone_list_row(int list, int row, int icon, const char *title, const char *subtitle) {
    if (list || row < 0 || row >= PH_ROWS_MAX) return;
    char t[2][PH_ROWTEXT]; cut(t[0], sizeof t[0], title); cut(t[1], sizeof t[1], subtitle);
    if (g_lrow[row].set && g_lrow[row].icon == icon && !memcmp(t, g_lrow[row].text, sizeof t)) return;
    g_lrow[row].icon = icon; memcpy(g_lrow[row].text, t, sizeof t); g_lrow[row].set = g_lrow[row].dirty = 1;
}
void phone_list_value(int list, int row, int32_t v) {
    if (list || row < 0 || row >= PH_ROWS_MAX || (g_lrow[row].set && g_lrow[row].value == v)) return;
    g_lrow[row].value = v; g_lrow[row].set = g_lrow[row].dirty = 1;
}
void phone_list_focus(int list, int row) {
    if (list || row < 0 || row >= PH_ROWS_MAX) return;
    g_lfocus = row; g_lfseq++; g_ldirty = 1;
}

static double g_acked, g_live_retry;
static uint32_t g_picture_acks;
static struct fb_pad_input g_pad;
static void reset_live_state(void);

// ---- requirements (App(requires=...)): while one is missing the app registers its "Needs" screen instead ----
static uint32_t g_unmet; static int g_needs, g_variant, g_vshown; static double g_tneeds;
static const uint8_t *g_scr = APP_SCREEN; static uint32_t g_scrsize = sizeof APP_SCREEN; static const uint32_t *g_psz = APP_PAGE_SIZE;
void phone_variant(int v) { if (APP_HAS_VARIANT) g_variant = !!v; }
static void reregister(const char *why) {
    L("%s", why);
    g_token = g_token * 1103515245u + 12345u;    // a new registration (the host drops the old one)
    g_reg = g_live = g_focused = g_screen_ok = 0;
    reset_live_state();
}
void phone_require(int i, int met) {
    if (i < 0 || i >= APP_NREQ) return;
    uint32_t u = met ? g_unmet & ~(1u << i) : g_unmet | 1u << i;
    if (u != g_unmet) { L("requirement %d %s", i, met ? "met" : "missing"); g_unmet = u; g_tdirty[0] = 1; }
}
int phone_needs(void) { return g_needs; }
static void needs_text(char *b, size_t n) {   // the Needs screen's TEXT(0): only the missing requirements (app.py needs_text)
    size_t o = 0; b[0] = 0;
#ifdef APP_HAS_REQS
    for (int i = 0; i < APP_NREQ && i < 32; i++) if (g_unmet & 1u << i) {
        int k = snprintf(b + o, n - o, "%s%s~n~~COLOR_GRAY_MID~%s~s~", o ? "~n~~n~" : "", APP_REQS[i][0], APP_REQS[i][1]);
        if (k < 0 || (size_t)k >= n - o) break; o += k;
    }
#endif
    (void)o; (void)n;
}
static void needs_tick(double t) {   // switch screens once the state has held for 3 s (a flaky check doesn't flap the app)
    if (!APP_NREQ || !g_unmet == !g_needs) { g_tneeds = t; return; }
    if (t - g_tneeds < 3) return;
    g_needs = !!g_unmet; g_vshown = -1; g_tdirty[0] = 1;
    reregister(g_needs ? "a requirement is missing: showing the Needs screen" : "requirements met: showing the app");
}
static void screen_tick(double t) {   // the screen to register: Needs, else the variant app.c chose, else the app's
    int v = g_needs ? -2 : g_variant;
    if (v == g_vshown) return;
    g_vshown = v;
    g_scr = v == -2 ? APP_NEEDS_SCREEN : v ? APP_SCREEN_V1 : APP_SCREEN;
    g_scrsize = v == -2 ? sizeof APP_NEEDS_SCREEN : v ? sizeof APP_SCREEN_V1 : sizeof APP_SCREEN;
    g_psz = v ? APP_PAGE_SIZE_V1 : APP_PAGE_SIZE;
    if (v != -2) reregister(v ? "showing the variant screens" : "showing the app's screens");
}
int phone_live(void) { return g_reg && g_live; }
int phone_lists_supported(void) { return !!(g_caps & PH_CAP_ROWS); }
#ifndef APP_HOST_CAPS
#define APP_HOST_CAPS PH_CAP_EXT   // the host caps requirement APP_REQ_HOST stands for (app_gen.h: | PH_CAP_ROWS with a list)
#endif
#ifndef APP_HAS_LIST
#define APP_HAS_LIST 0
#endif
int phone_focused(void) { return g_reg && g_focused; }
int phone_shown(void) { return !(g_caps & PH_CAP_SHOWN) ? -1 : g_reg && g_shown; }
int phone_live_picture_supported(void) {
    return PHONE_LIVE_PAGE >= 0 && !g_needs && g_reg && (g_caps & PH_CAP_LIVE_PAGE);
}
int phone_live_picture_visible(void) {
    if (!phone_live_picture_supported() || !g_live || phone_shown() != 1 || !(g_caps & PH_CAP_LIVE_VISIBLE)) return 0;
    double age = phone_now() - g_acked;
    return age >= 0 && age <= LIVE_VISIBLE_S;
}
int phone_pad_state(uint16_t *held, uint16_t *pressed) {
    if (!PHONE_LIVE_PAD || !phone_live_picture_visible() || !(g_caps & PH_CAP_PAD)) {
        *held = *pressed = g_pad.pressed = 0;
        return 0;
    }
    return fb_pad_take(&g_pad, phone_now(), held, pressed);
}

static void shown_set(int s) {   // from PH_EV_SHOWN / PH_EV_HIDDEN, or an ack that says otherwise (the event was lost)
    if (s == g_shown) return;
    g_shown = s; L("%s", s ? "on screen" : "off screen"); app_event(s ? PHONE_EV_SHOWN : PHONE_EV_HIDDEN); g_evs++;
}

// ---- the host link ----
static int g_sock = -1; static struct sockaddr_in g_host;
static void hdr(struct ph_hdr *h, int type, size_t len) {
    memset(h, 0, sizeof *h); h->type = type; h->ver = PH_VER; h->len = (uint16_t)len; h->token = g_token;
    strncpy(h->slug, APP_SLUG, sizeof h->slug - 1);
}
// ---- audio: reuse the registration socket, never wait for space or a reply ----
static int audio_handle, audio_paused;
static uint32_t audio_stream, audio_seq, audio_flags;

int phone_audio_open(unsigned flags) {
    if (!g_reg || !(g_caps & PH_CAP_AUDIO) || audio_handle || !audio_flags_valid(flags)) return -1;
    audio_flags = flags; audio_paused = 0;
    audio_stream = audio_stream % 0x7fffffff + 1;
    return audio_handle = (int)audio_stream;
}
static int audio_send(const int16_t *pcm, unsigned frames) {
    if (!g_reg || !(g_caps & PH_CAP_AUDIO)) return -1;
    struct audio_packet p;
    p.h = (struct audio_header){ AUDIO_PCM_VERSION, AUDIO_PCM, frames, audio_ms() };
    p.app = g_app_id; p.token = g_token; p.stream = audio_stream; p.seq = ++audio_seq; p.flags = audio_flags;
    if (frames) memcpy(p.pcm, pcm, frames * 4);
    size_t n = offsetof(struct audio_packet, pcm) + frames * 4;
    struct sockaddr_in to = g_host; to.sin_port = htons(AUDIO_PORT);
    return sendto(g_sock, &p, n, MSG_DONTWAIT, (struct sockaddr *)&to, sizeof to) == (ssize_t)n ? 0 : -1;
}
int phone_audio_write(int h, const int16_t *pcm, unsigned frames) {
    if (!h || h != audio_handle || (!pcm && frames)) return -1;
    if (audio_paused || !frames) return 0;
    if (frames > AUDIO_MAX) frames = AUDIO_MAX;
    return audio_send(pcm, frames) ? 0 : (int)frames;
}
int phone_audio_pause(int h, int paused) {
    if (!h || h != audio_handle) return -1;
    audio_paused = !!paused;
    return paused ? audio_send(NULL, 0) : 0;
}
int phone_audio_close(int h) {
    if (!h || h != audio_handle) return -1;
    audio_handle = 0;
    return audio_send(NULL, 0);
}

static void tx(const void *m, size_t n) { sendto(g_sock, m, n, 0, (const struct sockaddr *)&g_host, sizeof g_host); }
static uint32_t build_id(void) {   // FNV-1a of the default screen: the same for its variants
    static uint32_t h; if (h) return h; h = 2166136261u;
    for (size_t i = 0; i < sizeof APP_SCREEN; i++) h = (h ^ APP_SCREEN[i]) * 16777619u;
    return h ? h : 1;
}
static void send_reg(void) {
    struct ph_reg m; memset(&m, 0, sizeof m); hdr(&m.h, PH_REG, sizeof m);
    strncpy(m.name, APP_NAME, sizeof m.name - 1); strncpy(m.version, APP_VERSION, sizeof m.version - 1); m.glyph = APP_GLYPH; m.nev = APP_NEVENTS; m.card = APP_CARD; m.card_art = APP_CARD_ART; m.screen_size = g_scrsize;
    for (int i = 0; i < APP_NEVENTS; i++) { if (i < PH_MAXEV) m.ev[i] = APP_EVENT_HASH[i]; else m.ev_ext[i - PH_MAXEV] = APP_EVENT_HASH[i]; }
    m.nev = APP_NEVENTS < PH_MAXEV ? APP_NEVENTS : PH_MAXEV; m.nev_ext = APP_NEVENTS > PH_MAXEV ? APP_NEVENTS - PH_MAXEV : 0;
    m.npics = APP_NPICS; m.npages = g_needs ? 1 : APP_NPAGES; m.tabs = g_needs ? 0 : APP_TABS; m.flags = (g_needs ? 0 : APP_SINGLE ? PH_REG_SINGLE : 0) | (APP_TAGGED ? PH_REG_TAGGED : 0);
    if (PHONE_LIVE_PAGE >= 0 && !g_needs && APP_PICS[0].data) {
        m.flags |= PH_REG_LIVE_PAGE;
        if (PHONE_LIVE_PAD) m.flags |= PH_REG_LIVE_PAD;
        if (PHONE_LIVE_PAD && PHONE_LIVE_OPTIONS) m.flags |= PH_REG_OPTIONS;
        m.live_page = PHONE_LIVE_PAGE;
    }
    for (int i = 0; i < m.npages; i++) m.page_size[i] = g_needs ? g_scrsize : g_psz[i];
    for (int i = 0; i < APP_NPICS; i++) { m.pic_key[i] = APP_PICS[i].key; m.pic_size[i] = APP_PICS[i].size; m.pic_w[i] = APP_PICS[i].w; m.pic_h[i] = APP_PICS[i].h; m.pic_fmt[i] = APP_PICS[i].fmt; }
#ifdef APP_ICON_GLYPH
    m.flags |= PH_REG_ICON;
    m.pad[0] = APP_GLYPH;
    m.glyph = APP_ICON_GLYPH;   // the old borrowed icon where available, otherwise the glyph
#endif
    m.build = g_needs ? 0 : build_id();
    tx(&m, sizeof m);
}
static void send_screen(void) {
    static struct ph_scr m;
    for (uint32_t off = 0; off < g_scrsize; off += PH_CHUNK) {
        uint32_t n = g_scrsize - off < PH_CHUNK ? g_scrsize - off : PH_CHUNK;
        hdr(&m.h, PH_SCR, offsetof(struct ph_scr, data) + n); m.off = off; m.n = n; memcpy(m.data, g_scr + off, n);
        tx(&m, offsetof(struct ph_scr, data) + n); usleep(1500);   // (paced: the host reads every 5-20 ms)
    }
}
// phone_picture(): a picture's current pixels (NULL: the built-in ones) and their generation (0 = as registered)
static uint8_t *g_pdata[APP_NPICS ? APP_NPICS : 1], g_pgen[APP_NPICS ? APP_NPICS : 1], g_presend[APP_NPICS ? APP_NPICS : 1];
static void clear_live_picture(void) {
    free(g_pdata[0]); g_pdata[0] = NULL; g_presend[0] = 0; g_live_retry = 0;
}
static void leave_live_page(void) {
    if (PHONE_LIVE_PAGE < 0) return;
    clear_live_picture();
    g_caps &= ~PH_CAP_LIVE_VISIBLE;
    g_pad.active = 0; g_pad.held = g_pad.pressed = 0;   // keep the sequence to ignore late samples
}
static void reset_live_state(void) {
    g_picture_acks = 0;
    g_pad = (struct fb_pad_input){0};
    leave_live_page();
    if (PHONE_LIVE_PAGE >= 0) g_pgen[0] = 0;
}
static struct ph_commit g_commit;
static uint32_t g_sync;
static int g_frames;
void phone_sync_frames(uint32_t mask) {
    if (PHONE_LIVE_PAGE >= 0) mask &= ~1u;   // slot zero belongs to the live page
    uint32_t limit = (g_caps & PH_CAP_COMMIT_64K) ? PH_SYNC_SIZE : 16384;
    for (int i = 0; i < APP_NPICS; i++) if (APP_PICS[i].size > limit) mask &= ~(1u << i);
    g_sync = g_reg && (g_caps & PH_CAP_COMMIT) && phone_shown() == 1 && __builtin_popcount(mask) <= PH_SYNC_MAX ? mask : 0;
    for (int i = 0; i < APP_NPICS; i++) if (!(g_sync >> i & 1)) g_commit.gen[i] = 0;
}
static void send_pic(int i, uint8_t gen, uint8_t flags) {
    static struct ph_pic m; const uint8_t *d = g_pdata[i] ? g_pdata[i] : APP_PICS[i].data;
    if (!i && PHONE_LIVE_PAGE >= 0 && !gen) d = APP_PICS[0].data;   // never register a frame as the still
    for (uint32_t off = 0; off < APP_PICS[i].size; off += PH_CHUNK) {
        uint32_t n = APP_PICS[i].size - off < PH_CHUNK ? APP_PICS[i].size - off : PH_CHUNK;
        hdr(&m.h, PH_PIC, offsetof(struct ph_pic, data) + n); m.idx = (uint8_t)i; m.gen = gen; m.flags = flags; m.off = off; m.n = n; memcpy(m.data, d + off, n);
        tx(&m, offsetof(struct ph_pic, data) + n);
        if (flags & PH_PIC_SYNC) continue;
        if (!i && PHONE_LIVE_PAGE >= 0 && gen) {
            if (off + n < APP_PICS[i].size && (off + n) % (4u * PH_CHUNK) == 0) usleep(750);
        } else usleep(300);
    }
}
static void send_pics(uint32_t have) {     // the pictures the host doesn't have yet (a new registration: generation 0)
    for (int i = 0; i < APP_NPICS; i++) if (APP_PICS[i].data && !(have >> i & 1) && !g_commit.gen[i]) {
        if (i || PHONE_LIVE_PAGE < 0) g_pgen[i] = g_presend[i] = 0;
        send_pic(i, 0, 0);
    }
}
int phone_picture(int i, const void *bc7, uint32_t size) {
    if (i < 0 || i >= APP_MUTABLE_PICS || !APP_PICS[i].data || (bc7 && size != APP_PICS[i].size)) return -1;
    int page = !i && PHONE_LIVE_PAGE >= 0;
    if (page && (!bc7 || !phone_live_picture_visible())) { clear_live_picture(); return 0; }
    if (bc7 ? (g_pdata[i] && !memcmp(g_pdata[i], bc7, size)) : !g_pdata[i]) return 0;   // already showing it
    if (bc7) { if (!g_pdata[i] && !(g_pdata[i] = malloc(size))) return -1; memcpy(g_pdata[i], bc7, size); } else { free(g_pdata[i]); g_pdata[i] = NULL; }
    if (page) { g_presend[i] = 2; return 0; }   // only the frame sent below consumes a generation
    g_pgen[i] = g_pgen[i] == 255 ? 1 : g_pgen[i] + 1; g_presend[i] = 3;   // sent now and twice more (UDP: the host keeps what it has)
    return 0;
}
int phone_frame(int i, const void *bc7, uint32_t size) {   // one frame of moving pictures: sent once, now (the newest wins)
    if (i < 0 || i >= APP_MUTABLE_PICS || !bc7 || size != APP_PICS[i].size) return -1;
    if (!g_reg) return 0;
    if (!i && PHONE_LIVE_PAGE >= 0) return phone_picture(i, bc7, size);
    int sync = g_sync >> i & 1, temp = !APP_PICS[i].data;
    if (temp && (!sync || !(g_caps & PH_CAP_COMMIT_64K))) return -1;
    if (!g_pdata[i] && !(g_pdata[i] = malloc(size))) return -1;
    memcpy(g_pdata[i], bc7, size);   // what a new registration sends, and phone_picture() compares against
    g_pgen[i] = g_pgen[i] == 255 ? 1 : g_pgen[i] + 1; g_presend[i] = 0;
    if (sync) { g_commit.gen[i] = g_pgen[i]; g_frames = 1; }
    send_pic(i, g_pgen[i], PH_PIC_LIVE | (sync ? PH_PIC_SYNC : 0) | (temp ? PH_PIC_TEMP : 0));
    return 0;
}
static void pics_tick(double t) {
    if (!g_reg) return;
    // Slot zero uses the same PH_PIC_LIVE ring as phone_frame. Retry once if that frame is still current.
    if (phone_live_picture_visible() && (g_picture_acks & 1u) && g_presend[0] &&
        (g_presend[0] == 2 || t >= g_live_retry || t < g_live_retry - LIVE_RETRY_S)) {
        if (g_presend[0] == 2) g_pgen[0] = g_pgen[0] == 255 ? 1 : g_pgen[0] + 1;
        g_presend[0]--; g_live_retry = t + LIVE_RETRY_S;
        send_pic(0, g_pgen[0], PH_PIC_LIVE);
    }
    static double tl; if (t - tl < 0.4) return; tl = t;
    for (int i = PHONE_LIVE_PAGE >= 0; i < APP_NPICS; i++) if (g_presend[i]) { g_presend[i]--; send_pic(i, g_pgen[i], 0); }
}
static void send_values(int all) {
    if (g_sync) {
        for (int i = 0; i < PHONE_INTS; i++) g_frames |= g_idirty[i];
        if (all || g_frames) {
            hdr(&g_commit.h, PH_COMMIT, sizeof g_commit); g_commit.seq++;
            memcpy(g_commit.iv, g_iv, sizeof g_iv); tx(&g_commit, sizeof g_commit);
            memset(g_idirty, 0, sizeof g_idirty); g_frames = 0;
        }
    } else for (int i = 0; i < PHONE_INTS; i++) if (all || g_idirty[i]) {
        struct ph_int m; memset(&m, 0, sizeof m); hdr(&m.h, PH_INT, sizeof m); m.i = i; m.v = g_iv[i]; tx(&m, sizeof m); g_idirty[i] = 0; }
    if (g_hotkey >= 0 && (all || g_hdirty)) {
        struct ph_int m; memset(&m, 0, sizeof m); hdr(&m.h, PH_INT, sizeof m); m.i = PH_I_CARD_HOTKEY; m.v = g_hotkey; tx(&m, sizeof m); g_hdirty = 0; }
    if (g_page >= 0 && g_pdirty) {
        struct ph_int m; memset(&m, 0, sizeof m); hdr(&m.h, PH_INT, sizeof m); m.i = PH_I_PAGE; m.v = g_page; tx(&m, sizeof m); g_pdirty = 0; }
    if (g_cshow >= 0 && (all || g_cdirty)) {
        struct ph_int m; memset(&m, 0, sizeof m); hdr(&m.h, PH_INT, sizeof m); m.i = PH_I_CARD_SHOW; m.v = g_cshow; tx(&m, sizeof m); g_cdirty = 0; }
    for (int i = 0; i < PHONE_TEXTS; i++) if (all || g_tdirty[i]) {
        struct ph_text m; memset(&m, 0, sizeof m); hdr(&m.h, PH_TEXT, sizeof m); m.i = i;
        if (i == 0 && g_needs) needs_text(m.s, PH_TEXTLEN); else memcpy(m.s, g_tv[i], PH_TEXTLEN);   // (the Needs screen's list: its own text 0)
        tx(&m, sizeof m); g_tdirty[i] = 0; }
}
static void send_rows(int all) {        // (all: every row set, again now and then; else what changed, 8 rows a tick at most)
    static uint32_t tok; static int had; int has = APP_HAS_LIST && (g_caps & PH_CAP_ROWS) && !g_needs;
    if (has && (tok != g_token || !had)) all = 1;   // (a new registration, or the host just said it has lists: every row)
    tok = g_token; had = has; if (!has) return;
    for (int i = 0, n = 0; i < PH_ROWS_MAX && (all || n < 8); i++) if (g_lrow[i].set && (all || g_lrow[i].dirty)) {
        struct ph_row m; memset(&m, 0, sizeof m); hdr(&m.h, PH_ROW, sizeof m); m.row = (uint8_t)i; m.icon = g_lrow[i].icon; m.value = g_lrow[i].value;
        memcpy(m.text, g_lrow[i].text, sizeof m.text); tx(&m, sizeof m); g_lrow[i].dirty = 0; n++; }
    if (all || g_ldirty) {   // (after the rows: a count that shows them comes with their texts)
        struct ph_rows m; memset(&m, 0, sizeof m); hdr(&m.h, PH_ROWS, sizeof m); m.count = g_lcount; m.focus = g_lfocus; m.focus_seq = g_lfseq;
        tx(&m, sizeof m); g_ldirty = 0; }
}
int sceUserServiceInitialize(void *); int sceSystemServiceLaunchWebBrowser(const char *uri, void *);
#include "text_input.h"
int phone_open_url(const char *url) {
    static int init; if (!init) { init = 1; sceUserServiceInitialize(0); }
    int r = sceSystemServiceLaunchWebBrowser(url, 0); L("browser %s: %#x", url, r); return r;
}
static void links(int ev) { for (int i = 0; i < APP_NLINKS; i++) if (APP_LINKS[i].ev == ev && APP_LINKS[i].url) phone_open_url(APP_LINKS[i].url); }
static void rx(void) {
    union { struct ph_hdr h; struct ph_ack a; struct ph_event e; struct ph_pad p; uint8_t b[512]; } m;
    for (;;) {
        ssize_t n = recv(g_sock, &m, sizeof m, MSG_DONTWAIT);
        if (n < (ssize_t)sizeof(struct ph_hdr)) return;
        if (m.h.ver != PH_VER || m.h.token != g_token || strncmp(m.h.slug, APP_SLUG, sizeof m.h.slug)) continue;
        if (m.h.type == PH_ACK && n >= (ssize_t)PH_ACK_V3) {
            uint32_t caps = n >= (ssize_t)PH_ACK_V4 ? m.a.caps : 0;   // (an older host: none)
            if (n < (ssize_t)sizeof m.a) caps &= PH_CAP_EXT;   // pre-shown hosts (including #9) used other bits
            if (n >= (ssize_t)PH_ACK_V5) {   // the game's process (FruitBasket 0.2.0's hosts): a new one -> PHONE_EV_GAME
                int was = g_game; g_game = m.a.game;
                if (g_gameknown && g_game != was) { reset_live_state(); L("the game changed: process %d -> %d", was, g_game); app_event(PHONE_EV_GAME); g_evs++; }
                g_gameknown = 1;
            }
            if (!g_capsknown || caps != g_caps) { L("host caps %x", caps); g_caps = caps; g_capsknown = 1; }
            if (APP_REQ_HOST >= 0) {   // (the app starts on its Needs screen: its own needs PhoneExt, which an older host lacks)
                phone_require(APP_REQ_HOST, (caps & APP_HOST_CAPS) == APP_HOST_CAPS);
                if (!g_unmet && g_needs) { g_needs = 0; g_tdirty[0] = 1; L("the host has what the app needs (caps %x)", caps); screen_tick(phone_now()); continue; }   // (at once: re-registers with the app's screen)
            }
            if (!g_reg) { L("registered with the host: app id %x", m.a.app_id); phone_sync_frames(0); send_values(1); }
            g_app_id = m.a.app_id; g_reg = 1; g_acked = phone_now();
            if (m.a.live != g_live) L("%s", m.a.live ? "live: on the phone" : "not live (no phone yet)");
            g_live = m.a.live; g_focused = m.a.focused;
            g_picture_acks = m.a.pics;
            if (caps & PH_CAP_SHOWN) shown_set(m.a.shown);
            if (!phone_live_picture_visible()) leave_live_page();
            if (!m.a.have_screen) send_screen();
            else if (!g_screen_ok) { g_screen_ok = 1; L("screen delivered"); }
            if (m.a.have_screen && m.a.pics != (uint32_t)((1ull << APP_NPICS) - 1)) send_pics(m.a.pics);
        } else if (m.h.type == PH_PAD && n == (ssize_t)sizeof m.p && m.h.len == sizeof m.p && m.p.active <= 1 &&
                   PHONE_LIVE_PAD && phone_live_picture_visible() && (g_caps & PH_CAP_PAD)) {
            fb_pad_receive(&g_pad, m.p.sequence, m.p.active, m.p.held, phone_now());
        } else if (m.h.type == PH_EVENT && n >= (ssize_t)sizeof m.e) {
            if (m.e.ev == PH_EV_HIDDEN || (m.e.ev >= PH_EV_PAGE && m.e.ev < PH_EV_PAGE + PH_VPAGES &&
                m.e.ev != PH_EV_PAGE + PHONE_LIVE_PAGE)) leave_live_page();
            if (m.e.ev < 0xE0 && m.e.ev != PH_EV_ROW && m.e.ev != PH_EV_ROW_FOCUS) note_repeat(m.e.ev);
#if APP_HAS_LIST
            if ((m.e.ev == PH_EV_ROW || m.e.ev == PH_EV_ROW_FOCUS) && m.e.pad[0] < PH_ROWS_MAX) {
                int ev = m.e.ev == PH_EV_ROW ? PHONE_EV_ROW(m.e.pad[0]) : PHONE_EV_ROW_FOCUS(m.e.pad[0]);
                note_repeat(ev); if (m.e.ev == PH_EV_ROW) L("event: list row %d", m.e.pad[0]); app_event(ev); g_evs++; }
            else
#endif
            if (m.e.ev < APP_NEVENTS) { L("event %s", APP_EVENTS[m.e.ev]); links(m.e.ev); app_event(m.e.ev); g_evs++; }
            else if (PHONE_EV_IS_LEFT(m.e.ev) && (m.e.ev & 0x7f) < APP_NEVENTS) { L("event %s (left)", APP_EVENTS[m.e.ev & 0x7f]); app_event(m.e.ev); g_evs++; }
            else if (m.e.ev == PH_EV_SHOWN || m.e.ev == PH_EV_HIDDEN) shown_set(m.e.ev == PH_EV_SHOWN);
            else if (m.e.ev >= 0xE0) { app_event(m.e.ev); g_evs++; }   // the host's: PHONE_EV_PAGE(n), PHONE_EV_CARD_*
        } else if (m.h.type == PH_RESET) {
            if (g_reg) L("host asked to register again");
            g_reg = g_live = g_focused = g_screen_ok = 0; reset_live_state(); shown_set(0);
        }
    }
}

int main(void) {
    kwrap_enable();   // before any thread: every kernel_* call behind one lock from here on (kwrap.c)
    mkdir(FB_ROOT, 0777); mkdir(FB_APPS, 0777); mkdir(DIR, 0777);
    log_open(); unlink(DIR "/stop");
    struct timeval tv; gettimeofday(&tv, NULL); g_token = (uint32_t)(tv.tv_sec * 1000003u ^ tv.tv_usec ^ (getpid() << 16));
    L("---- %s %s start (FruitBasket %s, SDK %s, screen %u bytes, %d events)", APP_NAME, APP_VERSION, FB_VERSION, FB_SDK_VERSION, (unsigned)sizeof APP_SCREEN, APP_NEVENTS);
    char tok[32]; snprintf(tok, sizeof tok, "%08x", g_token);
    { FILE *o = fopen(DIR "/owner", "w"); if (o) { fputs(tok, o); fclose(o); } }   // the newest run of this app wins
    { FILE *o = fopen("/data/gta6-fm/" APP_SLUG "/owner", "r+"); if (o) { fputs(tok, o); fclose(o); } }   // a pre-0.1 run: exits
    g_sock = socket(AF_INET, SOCK_DGRAM, 0);
    struct sockaddr_in me; memset(&me, 0, sizeof me); me.sin_family = AF_INET; me.sin_addr.s_addr = htonl(0x7f000001);
    if (g_sock < 0 || bind(g_sock, (struct sockaddr *)&me, sizeof me)) { L("no socket"); return 1; }
    memset(&g_host, 0, sizeof g_host); g_host.sin_family = AF_INET; g_host.sin_port = htons(PH_PORT); g_host.sin_addr.s_addr = htonl(0x7f000001);
    if (APP_REQ_HOST >= 0) { g_unmet = 1u << APP_REQ_HOST; g_needs = 1; }   // until an ACK says the host has PH_CAP_EXT: never
    screen_tick(phone_now());                                                // our screen on a host without PhoneExt / PAGE2
    app_init();
    double treg = 0, tping = 0, towner = 0, tvals = 0, ttick = 0, tlive = 0;
    for (;;) {
        // wait until the next tick is due (at most 100 ms), waking as soon as the host sends something (a button press:
        // its reply goes out at once); an early wake doesn't restart the wait, so ticks stay on time
        { double due = ttick + PHONE_TICK_S;
          if (phone_live_picture_visible() && tlive + LIVE_TICK_S < due) due = tlive + LIVE_TICK_S;
          due -= phone_now(); if (due < 0) due = 0; if (due > 0.1) due = 0.1;
          fd_set rs; FD_ZERO(&rs); FD_SET(g_sock, &rs); struct timeval w = {0, (int)(due * 1e6)}; select(g_sock + 1, &rs, NULL, NULL, &w); }
        double t = phone_now();
        rx(); if (ti_tick()) g_evs++;
        if (g_reg && t - tping > (phone_live_picture_supported() ? LIVE_PING_S : 1)) {
            tping = t; struct ph_hdr p; hdr(&p, PH_PING, sizeof p); tx(&p, sizeof p);
        }
        if (t - ttick < PHONE_TICK_S) {
            int fast = phone_live_picture_visible();
            if (!g_evs && (!fast || t - tlive < LIVE_TICK_S)) continue;
            g_evs = 0; tlive = t; app_tick(t);
            if (g_reg) { send_values(0); send_rows(0); }
            if (fast) pics_tick(t);
            continue;
        }
        ttick = tlive = t; g_evs = 0;
        if (phone_trigger("stop")) break;
        if (t - towner > 1) { towner = t; FILE *o = fopen(DIR "/owner", "r"); char b[32] = {0}; if (o) { fread(b, 1, sizeof b - 1, o); fclose(o); }
            if (b[0] && strcmp(b, tok)) { L("---- superseded by a newer run (%s), exiting", b); log_close(); return 0; } }
        if (g_reg && t - g_acked > PH_TIMEOUT) { L("host silent: registering again"); g_reg = g_live = g_focused = g_screen_ok = 0; reset_live_state(); shown_set(0); }
        if (!g_reg) { if (t - treg > 1) { treg = t; send_reg(); } }
        app_tick(t);   // then its values go out in the same tick, not the next one
        if (g_reg) { if (t - tvals > 5) { tvals = t; send_values(1); send_rows(1); } else { send_values(0); send_rows(0); } }   // all again now and then (UDP)
        if (prefs_flush(t, 0)) L("could not save settings, retrying in 5 seconds");
        game_tick(t); needs_tick(t); screen_tick(t); pics_tick(t);
    }
    if (phone_pref_save()) L("could not save settings on stop");
    struct ph_hdr b; hdr(&b, PH_BYE, sizeof b); tx(&b, sizeof b);
    L("---- %s stop", APP_NAME); log_close();
    return 0;
}
