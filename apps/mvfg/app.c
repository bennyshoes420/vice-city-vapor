// Frame Gen - ps5-mvfg's in-game menu on the phone (FruitBasket app, see docs/apps.md). Two sources:
// - the mirror (MVFG with menu_mirror, t89+): the app knows nothing about MVFG's rows. MVFG writes its menu to /data/ps5-fg/menu/model.txt (a tmp file renamed in
// place, whenever its pages, values or banners change): tab-separated records, one a line -
//   M  v=1  seq=<n>  ack=<the last command applied>  res=<ok|nochange|greyed|hidden|unknown|bad|none>  build=<tag>  open=<0|1>
//   P  <page>  <title>
//   R  <page>  <row id>  <flags>  <cur>  <npick>  <label>  <value>|<value>|...   (the rows the menu shows now, in
//        order; flags '-' or: g greyed, n next launch, l live (both guessed from the help), a action / sub-page, i info;
//        cur: an index into the values (an action row: the page it opens, or -1); npick: the values Left / Right step
//        through - one more value is shown only, e.g. OTHER)
//   H  <page>  <row id>  <help>          (text fields: "\n" and "\\" escaped)
//   B  <banner, or nothing>
// and applies the phone's Left / Right from /data/ps5-fg/menu/cmd (written the same way) through its own menu_pick:
//   seq=<n>  step  <row id>  <+1|-1>       (MVFG t89+; the next model carries ack=<n> and res=)
// so every switch, side effect and "at the next launch" stays MVFG's own.
// - otherwise (Sword's public MVFG, or no game yet) the switch folders: the app's own table of MVFG's rows (LOCAL,
//   from MVFG t73's menu.inc) is read from and written to /data/ps5-fg/switches/<name> as the in-game menu does.
// Both fill the same rows (g_r). The phone's pages are MVFG's main page,
// Tuning, Game patches and Upscaling (MV_PAGE); MVFG's sub-page rows are the phone's tabs and not shown as rows. The
// main page also gets the menu style row (MVFG picks its style with Triangle; the phone keeps FruitBasket's look).
// Screen (layout.py): int 1 = the page's row count (int 2 = the style, unused by the layout); text 0 the live line, text 1 the banner / a
// note, text 2 the row names, text 3 their values ("~n~ ~n~" between rows: one row = two lines).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "phone.h"
#include "app_gen.h"
#include "proto.h"
#include "fbutil.h"
#ifdef MVFG_MAIN
#define PAYLOAD "ps5_mvfg_main"   // apps/mvfg_main: ps5-mvfg's main builds
#else
#define PAYLOAD "ps5_mvfg"
#endif

#define FG "/data/ps5-fg/"
#define SW FG "switches/"
#define MODEL FG "menu/model.txt"
#define CMD FG "menu/cmd"
#define NPAGES 4
#define MAXROWS 9                  // layout.py MAXROWS
#define MAXR 64                    // rows in the model, all pages
#define MAXV 16
static const int MV_PAGE[NPAGES] = {0, 1, 2, 4};   // the phone's page -> MVFG's (0 main, 1 tuning, 2 game patches, 4 upscaling)

static int sw_on(const char *name) { char p[96]; struct stat st; snprintf(p, sizeof p, SW "%s", name); return stat(p, &st) == 0; }
static void sw_set(const char *name, int on) {
    char p[96]; snprintf(p, sizeof p, SW "%s", name);
    if (on) mkdir(p, 0777); else if (rmdir(p) != 0) unlink(p);
}
// the in-game menu's styles (its MD_THEME_SLUGS; none switched on = REFINED)
#define NSTYLES 11
static const char *const STYLES[NSTYLES] = {"classic", "refined", "tiles", "neon-max", "sunset", "cyber", "clean", "luxe", "terminal", "aurora", "racing"};
static int style(void) {
    char n[32];
    for (int k = 0; k < NSTYLES; k++) { snprintf(n, sizeof n, "menu-style-%s", STYLES[k]); if (sw_on(n)) return k; }
    return 1;
}
static void set_style(int s) {
    char n[32];
    for (int k = 0; k < NSTYLES; k++) { snprintf(n, sizeof n, "menu-style-%s", STYLES[k]); sw_set(n, k == s); }
}

// the live line: real fps and frames per real one (ps5-lsfg-run.txt), temperatures and power (ps5-fg-sensors.txt)
static int grab(const char *path, char *buf, size_t n) {   // only a file written in the last 15 s (MVFG leaves its last one behind)
    struct stat st; if (stat(path, &st) || st.st_mtime + 15 < time(NULL)) return -1;
    FILE *f = fopen(path, "r"); if (!f) return -1;
    size_t k = fread(buf, 1, n - 1, f); buf[k] = 0; fclose(f); return 0;
}
static void live_line(void) {   // as ps5-mvfg's overlay: a line each, gray labels
    #define LB "~COLOR_GRAY_MID~"
    char b[8192], out[320] = ""; size_t o = 0;
    #define OUT(...) do { int n_ = snprintf(out + o, sizeof out - o, __VA_ARGS__); if (n_ > 0 && o + n_ < sizeof out) o += n_; } while (0)
    if (!grab(FG "logs/ps5-lsfg-run.txt", b, sizeof b)) {
        const char *m = strstr(b, "measured real interval "), *g = strstr(b, "multi: gens ");
        double fps = 0; int gens = 0;
        if (m && (m = strchr(m, '('))) fps = atof(m + 1);
        if (g) gens = atoi(g + 12);
        if (fps > 1) OUT("%d " LB "REAL~s~   %d " LB "TOTAL~s~", (int)(fps + 0.5), (int)(fps * (1 + gens) + 0.5));
    }
    if (!grab(FG "logs/ps5-fg-sensors.txt", b, sizeof b)) {
        const char *c = strstr(b, "cpu_c="), *cp = strstr(b, "cpu_pct="), *g = strstr(b, "gpu_c="), *gm = strstr(b, "gpu_mhz="),
                   *f = strstr(b, "fan_pct="), *w = strstr(b, "power_w=");
        if (c) { OUT("%s" LB "CPU~s~  %d\xc2\xb0" "C", o ? "~n~" : "", atoi(c + 6)); if (cp) OUT("   %d%%", atoi(cp + 8)); }
        if (g) { OUT("%s" LB "GPU~s~  %d\xc2\xb0" "C", o ? "~n~" : "", atoi(g + 6)); if (gm) OUT("   %d MHz", atoi(gm + 8)); }
        if (f) OUT("%s" LB "FAN~s~  %d%%", o ? "~n~" : "", atoi(f + 8));
        if (w) OUT("%s" LB "APU~s~  %d W", o ? "~n~" : "", atoi(w + 8));
    }
    if (!o) {   // not running: why, and where its switch is (FruitBasket: the payload package PAYLOAD)
        struct stat st;
        if (stat(FB_APPS "/" PAYLOAD "/app.elf", &st)) OUT("~COLOR_VALUE_NEGATIVE~NOT INSTALLED~s~~n~" LB "Install it: FruitBasket \xe2\x86\x92 Apps \xe2\x86\x92 " APP_NAME "~s~");
        else if (!stat(FB_APPS "/" PAYLOAD "/disabled", &st)) OUT("~COLOR_VALUE_NEGATIVE~OFF~s~~n~" LB "Turn it on: FruitBasket \xe2\x86\x92 Installed \xe2\x86\x92 " APP_NAME " \xe2\x86\x92 Includes~s~");
        else if (fb_running("name auto-ps5-mvfg.elf; lock " FG "state/auto.pid")) OUT(LB "Frame gen loads once you're in the world~s~");   // (its launcher runs: this game is still loading)
        else OUT("~COLOR_VALUE_NEGATIVE~NOT RUNNING~s~~n~" LB "It starts with FruitBasket, before the game: send FruitBasket, then launch the game~s~");
    }
    #undef OUT
    #undef LB
    phone_text(0, out[0] ? out : " ");
}

// The theme the screen is drawn in (int 2) is read only when the phone becomes live (app start, a new game session),
// never while the screen may be up: changing it under the open screen ended the game twice on the console
// (2026-12-08, ~10 s after the change, the in-game menu closed - it re-themes a few hundred elements at once). A style
// picked meanwhile shows its name in the style row (text 3) and applies from the next launch.
static int g_theme = -1;
static void style_name(char *d, size_t n, int s) {
    size_t k = 0; for (const char *c = STYLES[s]; *c && k + 1 < n; c++) d[k++] = *c == '-' ? ' ' : (char)(*c >= 'a' && *c <= 'z' ? *c - 32 : *c);
    d[k] = 0;
}
// ---- the model ----
struct mrow { int page, cur, nv, npick; char id[24], flags[8], label[40], help[160], v[MAXV][24]; };
static struct mrow g_r[MAXR]; static int g_nr;
static char g_banner[160], g_build[24];
static long g_ack = -1;
static time_t g_mtime;
static int g_page;
static double g_now;
static int has(const struct mrow *r, char f) { return strchr(r->flags, f) != NULL; }
static struct mrow *find(const char *id) { for (int i = 0; i < g_nr; i++) if (!strcmp(g_r[i].id, id)) return &g_r[i]; return NULL; }
static char *fld(char **s) {   // the next tab-separated field (NULL: none)
    if (!*s) return NULL;
    char *f = *s, *t = strchr(f, '\t');
    if (t) { *t = 0; *s = t + 1; } else *s = NULL;
    return f;
}
static void unescape(char *d, size_t n, const char *s) {   // "\n" -> a space (one line on the phone), "\\" -> "\"
    size_t k = 0;
    for (; *s && k + 1 < n; s++) {
        if (s[0] == '\\' && s[1] == 'n') { d[k++] = ' '; s++; }
        else if (s[0] == '\\' && s[1] == '\\') { d[k++] = '\\'; s++; }
        else d[k++] = *s;
    }
    d[k] = 0;
}
// a step the phone sent and MVFG hasn't acknowledged: the row shows it meanwhile
static long g_seq; static char g_pend_id[24]; static int g_pend_v = -1; static double g_pend_t;
static void model_read(void) {
    struct stat st;
    if (stat(MODEL, &st) != 0) { g_nr = 0; return; }
    if (st.st_mtime == g_mtime && g_nr) return;
    static char b[32768]; if (grab(MODEL, b, sizeof b)) return;
    g_mtime = st.st_mtime;
    g_nr = 0; g_banner[0] = 0;
    for (char *line = b, *nl; line && *line; line = nl) {
        nl = strchr(line, '\n'); if (nl) *nl++ = 0;
        size_t L = strlen(line); if (L && line[L - 1] == '\r') line[L - 1] = 0;
        char *s = line, *k = fld(&s);
        if (!k) continue;
        if (!strcmp(k, "M")) {
            for (char *f; (f = fld(&s));) {
                if (!strncmp(f, "ack=", 4)) g_ack = atol(f + 4);
                else if (!strncmp(f, "build=", 6)) snprintf(g_build, sizeof g_build, "%s", f + 6);
            }
        } else if (!strcmp(k, "R") && g_nr < MAXR) {
            struct mrow *r = &g_r[g_nr]; memset(r, 0, sizeof *r);
            char *pg = fld(&s), *id = fld(&s), *fl = fld(&s), *cu = fld(&s), *np = fld(&s), *lb = fld(&s), *vs = fld(&s);
            if (!pg || !id || !fl || !cu || !np || !lb) continue;
            r->page = atoi(pg); r->cur = atoi(cu); r->npick = atoi(np);
            snprintf(r->id, sizeof r->id, "%s", id); snprintf(r->flags, sizeof r->flags, "%s", fl);
            unescape(r->label, sizeof r->label, lb);
            for (char *v = vs, *bar; v && *v && r->nv < MAXV; v = bar) {
                bar = strchr(v, '|'); if (bar) *bar++ = 0;
                unescape(r->v[r->nv++], sizeof r->v[0], v);
            }
            if (r->npick > r->nv || r->npick < 0) r->npick = r->nv;
            g_nr++;
        } else if (!strcmp(k, "H")) {
            fld(&s); char *id = fld(&s), *h = fld(&s); struct mrow *r = id && h ? find(id) : NULL;
            if (r) unescape(r->help, sizeof r->help, h);
        } else if (!strcmp(k, "B")) { char *t = fld(&s); if (t) unescape(g_banner, sizeof g_banner, t); }
    }
    if (g_pend_v >= 0 && g_ack >= g_seq) g_pend_v = -1;   // MVFG applied the step: its value shows
}

// ---- the fallback: MVFG's switch folders (MVFG keeps every setting as /data/ps5-fg/switches/<name>, there = on) ----
// a value: its label and the switches on for it, space-separated (a "~" switch is written, not read). A row owns every
// switch of its values plus `extra` (cleared).
#define NOPT 6
struct opt { const char *label, *on; };
struct lrow { int page; const char *id, *label; struct opt o[NOPT]; const char *extra; };
static const struct lrow LOCAL[] = {
    {0, "mode", "Mode", {{"40→120", "patch-120hz"}, {"60→120", "gens1 patch-fps-full patch-120hz"}, {"30→60", ""},
                         {"UNLOCKED", "gens0 patch-fps-unlock"}, {"OFF", "gens0"}}, "patch-fps-40"},
    {0, "gen", "Generator", {{"MOTION", "~mvfg"}, {"LSFG", "lsfg"}, {"FSR3", "fsr3"}}, "hybrid"},
    {0, "rcas", "Sharpness", {{"OFF", ""}, {"LOW", "rcas-low"}, {"MED", "rcas-med"}, {"HIGH", "rcas-high"}}, NULL},
    {0, "color", "Color & contrast", {{"OFF", ""}, {"SUBTLE", "color-subtle"}, {"VIVID", "color-vivid"}, {"CINEMA", "color-cinema"}}, NULL},
    {1, "antilag", "Anti-Lag", {{"OFF", ""}, {"ON", "antilag"}}, NULL},
    {1, "hud", "HUD", {{"DETECT", "~huddetect"}, {"ALWAYS", "hudalways"}, {"SOFT", "nohudmask ~huddetect"}}, NULL},
    {2, "overlay", "Overlay", {{"OFF", ""}, {"STATS", "stats"}, {"GAME FPS", "patch-fpscounter"}, {"BOTH", "stats patch-fpscounter"}}, NULL},
    {2, "blur", "Motion blur", {{"ON", ""}, {"OFF", "patch-noblur"}}, NULL},
    {2, "skipintro", "Skip intro logos", {{"OFF", ""}, {"ON", "patch-skipintro"}}, NULL},
    {2, "lightgfx", "Lighter shadows", {{"AUTO", ""}, {"ON", "patch-lightgfx"}, {"OFF", "patch-lightgfx-off"}}, NULL},
    {2, "weather", "Weather fix", {{"OFF", ""}, {"DYNAMIC", "patch-weather"}, {"STORY", "patch-weather-story"}, {"BOTH", "patch-weather patch-weather-story"}}, NULL},
    {2, "fov", "Field of view", {{"100 %", ""}, {"110 %", "patch-fov-110"}, {"120 %", "patch-fov-120"}, {"130 %", "patch-fov-130"}, {"140 %", "patch-fov-140"}}, NULL},
    {4, "upscaler", "Upscaler", {{"OFF", ""}, {"GAME TAA", "upscaler-taa"}, {"FSR4 LITE", "upscaler-taa upscaler-fsr4"}, {"FSR4", "upscaler-taa upscaler-fsr4full"}}, NULL},
    {4, "output", "Output", {{"1440P", ""}, {"4K", "output-4k"}}, NULL},
    {4, "render", "Render resolution", {{"1440P", ""}, {"1080P", "render-1080"}, {"720P", "render-720"}}, NULL},
    {4, "lodbias", "Texture detail", {{"OFF", ""}, {"AUTO", "lodbias-auto"}}, NULL},
    {4, "ulkeep", "Keep after restart", {{"OFF", ""}, {"ON", "upscale-keep"}}, NULL},
};
#define NLOCAL ((int)(sizeof LOCAL / sizeof LOCAL[0]))
// FSR4 LITE / FSR4 only in MVFG's FSR4 builds: such a build writes logs/ps5-fsr4-f4.txt when its module starts (every
// build writes logs/ps5-lsfg-ok.txt then), so that log as new as the session's = an FSR4 build
static int g_f4;
static void f4_check(void) {
    struct stat f, ok;
    int have = stat(FG "logs/ps5-fsr4-f4.txt", &f) == 0;
    g_f4 = have && (stat(FG "logs/ps5-lsfg-ok.txt", &ok) != 0 || f.st_mtime + 120 >= ok.st_mtime);
}
static int is_fsr4(const struct opt *o) { return o->on && strstr(o->on, "fsr4") != NULL; }
static int nopts(const struct lrow *r) {   // the values a press steps through (no FSR4 ones without an FSR4 build)
    int n = 0; while (n < NOPT && r->o[n].label && (g_f4 || !is_fsr4(&r->o[n]))) n++;
    return n;
}
struct sws { int n; char name[8][40]; unsigned char wonly[8]; };
static void words(const char *s, struct sws *w) {
    w->n = 0;
    while (s && *s && w->n < 8) {
        while (*s == ' ') s++;
        size_t l = strcspn(s, " "); if (!l) break;
        int ro = *s == '~'; w->wonly[w->n] = (unsigned char)ro;
        snprintf(w->name[w->n++], sizeof w->name[0], "%.*s", (int)(l - ro), s + ro); s += l;
    }
}
static int in(const struct sws *w, const char *name, int read) {   // name among w's (read: not the written-only ones)
    for (int i = 0; i < w->n; i++) if ((!read || !w->wonly[i]) && !strcmp(w->name[i], name)) return 1;
    return 0;
}
// the row's value: the one whose (read) switches are on and no other switch the row owns is; none: OTHER (= all values)
static int lvalue(const struct lrow *r) {
    int n = 0; while (n < NOPT && r->o[n].label) n++;
    struct sws w[NOPT], x; words(r->extra, &x);
    for (int k = 0; k < n; k++) words(r->o[k].on, &w[k]);
    for (int k = 0; k < n; k++) {
        int ok = 1;
        for (int i = 0; i < w[k].n && ok; i++) if (!w[k].wonly[i] && !sw_on(w[k].name[i])) ok = 0;
        for (int j = 0; j < n && ok; j++) if (j != k)
            for (int i = 0; i < w[j].n && ok; i++) if (!w[j].wonly[i] && !in(&w[k], w[j].name[i], 1) && sw_on(w[j].name[i])) ok = 0;
        for (int i = 0; i < x.n && ok; i++) if (sw_on(x.name[i])) ok = 0;
        if (ok) return !g_f4 && is_fsr4(&r->o[k]) ? 1 : k;   // a build without FSR4 runs GAME TAA with an FSR4 switch on
    }
    // MVFG reads 40 -> 120 with the 40 LOCK patch too (menu_mode_from_switches)
    if (!strcmp(r->id, "mode") && sw_on("patch-120hz") && sw_on("patch-fps-40") && !sw_on("gens0") && !sw_on("gens1") &&
        !sw_on("patch-fps-unlock") && !sw_on("patch-fps-full")) return 0;
    return -1;
}
static void lset(const struct lrow *r, int v) {   // the value's switches on, the row's others off
    struct sws w, mine, x; words(r->o[v].on, &mine); words(r->extra, &x);
    for (int k = 0; k < NOPT && r->o[k].label; k++) if (k != v) { words(r->o[k].on, &w); for (int i = 0; i < w.n; i++) if (!in(&mine, w.name[i], 0)) sw_set(w.name[i], 0); }
    for (int i = 0; i < x.n; i++) sw_set(x.name[i], 0);
    for (int i = 0; i < mine.n; i++) sw_set(mine.name[i], 1);
    if (is_fsr4(&r->o[v])) sw_set("upscale-keep", 1);   // MVFG t85+: FSR4 at launch needs Keep after restart too
}
static void local_model(void) {   // g_r from the switch folders
    g_nr = 0; g_banner[0] = 0;
    for (int i = 0; i < NLOCAL && g_nr < MAXR; i++) {
        const struct lrow *l = &LOCAL[i]; struct mrow *r = &g_r[g_nr++]; memset(r, 0, sizeof *r);
        r->page = l->page; snprintf(r->id, sizeof r->id, "%s", l->id); snprintf(r->label, sizeof r->label, "%s", l->label);
        snprintf(r->flags, sizeof r->flags, "-");
        r->npick = nopts(l);
        for (int k = 0; k < r->npick; k++) snprintf(r->v[r->nv++], sizeof r->v[0], "%s", l->o[k].label);
        snprintf(r->v[r->nv++], sizeof r->v[0], "OTHER");
        int v = lvalue(l); r->cur = v >= 0 && v < r->npick ? v : r->npick;
    }
}
static const struct lrow *local_row(const char *id) { for (int i = 0; i < NLOCAL; i++) if (!strcmp(LOCAL[i].id, id)) return &LOCAL[i]; return NULL; }
// The mirror is live when MVFG wrote model.txt this session: within 15 s (MVFG t92+ rewrites it every 5 s; up= moves),
// or at / after its module's start in this game (logs/ps5-lsfg-ok.txt; a quiet t89-t91 writes only on changes).
// Otherwise (no mirror in this MVFG, a file left from an earlier session, no game) the switch folders.
static int g_mirror;
static void source(void) {
    struct stat m, ok; time_t now = time(NULL);
    int live = stat(MODEL, &m) == 0 && (m.st_mtime + 15 >= now || (stat(FG "logs/ps5-lsfg-ok.txt", &ok) == 0 && m.st_mtime + 5 >= ok.st_mtime));
    if (live != g_mirror) phone_log("source: %s", live ? "MVFG's menu (mirror)" : "the switch folders");
    g_mirror = live;
    if (live) model_read(); else { g_mtime = 0; f4_check(); local_model(); }
}
static int fresh(void) { return g_nr > 0; }
// the phone page's rows: MVFG's, less its action rows (sub-pages, Save as preset), plus the style row on the main page
#define STYLE_ROW (-2)
static int page_rows(int out[MAXROWS]) {
    int n = 0;
    for (int i = 0; i < g_nr && n < MAXROWS; i++) if (g_r[i].page == MV_PAGE[g_page] && !has(&g_r[i], 'a')) out[n++] = i;
    if (g_page == 0 && n < MAXROWS) out[n++] = STYLE_ROW;
    return n;
}
static void upper(char *d, size_t n, const char *s) {
    size_t k = 0; for (; *s && k + 1 < n; s++) d[k++] = (char)(*s >= 'a' && *s <= 'z' ? *s - 32 : *s);
    d[k] = 0;
}
static double g_help_t = -100; static char g_help[160];
static void show(void) {
    char names[512], vals[512], msg[200], t[64], nm[24];
    size_t a = 0, b = 0;
    int idx[MAXROWS], n = 0, s = style();
    if (g_theme < 0) g_theme = s;
    style_name(nm, sizeof nm, s);
    struct stat st;
    if (stat(SW, &st) != 0) snprintf(msg, sizeof msg, "MVFG is not on this console (no /data/ps5-fg).");
    
    else if (g_banner[0]) snprintf(msg, sizeof msg, "%s", g_banner);
    else if (g_now - g_help_t < 6 && g_help[0]) snprintf(msg, sizeof msg, "%s", g_help);
    else if (s != g_theme) snprintf(msg, sizeof msg, "Menu style %s: from the next launch.", nm);
    else snprintf(msg, sizeof msg, " ");
    if (fresh()) n = page_rows(idx);
    names[0] = vals[0] = 0;
    for (int k = 0; k < n; k++) {
        const char *sep = k ? "~n~ ~n~" : "";
        if (idx[k] == STYLE_ROW) {
            a += (size_t)snprintf(names + a, sizeof names - a, "%sMENU STYLE", sep);
            b += (size_t)snprintf(vals + b, sizeof vals - b, "%s<  %s  >", sep, nm);
            continue;
        }
        const struct mrow *r = &g_r[idx[k]];
        int v = (g_pend_v >= 0 && !strcmp(r->id, g_pend_id) && g_now - g_pend_t < 3) ? g_pend_v : r->cur;
        upper(t, sizeof t, r->label);
        a += (size_t)snprintf(names + a, sizeof names - a, "%s%s", sep, t);
        const char *val = v >= 0 && v < r->nv ? r->v[v] : "";
        if (has(r, 'i') || !r->nv) b += (size_t)snprintf(vals + b, sizeof vals - b, "%s%s", sep, val[0] ? val : " ");
        else if (has(r, 'g') || !r->npick) b += (size_t)snprintf(vals + b, sizeof vals - b, "%s%s   ", sep, val);
        else b += (size_t)snprintf(vals + b, sizeof vals - b, "%s<  %s  >", sep, val);
        if (a >= sizeof names || b >= sizeof vals) break;
    }
    phone_text(1, msg); phone_text(2, names[0] ? names : " "); phone_text(3, vals[0] ? vals : " ");
    phone_int(1, n); phone_int(2, g_theme);
}
static void send_cmd(const struct mrow *r, int dir) {
    char line[96]; FILE *f;
    if (!g_seq) g_seq = (long)time(NULL);
    g_seq++;
    mkdir(FG "menu", 0777);
    snprintf(line, sizeof line, "seq=%ld\tstep\t%s\t%+d\n", g_seq, r->id, dir);
    if (!(f = fopen(CMD ".tmp", "w"))) { phone_log("can't write %s", CMD ".tmp"); return; }
    fputs(line, f); fclose(f);
    if (rename(CMD ".tmp", CMD) != 0) phone_log("can't rename the command");
    // shown at once: the next value (MVFG may still skip one, its ack brings its own)
    if (r->nv) {
        int m = r->npick ? r->npick : r->nv;
        int v = r->cur < 0 || r->cur >= m ? (dir > 0 ? 0 : m - 1) : (r->cur + dir + m) % m;
        snprintf(g_pend_id, sizeof g_pend_id, "%s", r->id); g_pend_v = v; g_pend_t = g_now;
    }
    if (r->help[0]) { snprintf(g_help, sizeof g_help, "%s", r->help); g_help_t = g_now; }
    phone_log("seq %ld: step %s %+d (%s)", g_seq, r->id, dir, r->label);
}

void app_init(void) { source(); show(); live_line(); }
static double g_t, g_tl; static int g_was_live;
void app_tick(double t) {
    g_now = t;
    int lv = phone_live(); if (lv && !g_was_live) { g_theme = style(); } g_was_live = lv;   // a new session: its theme
    if (t - g_t > 0.3) { struct stat st; g_t = t; phone_require(0, stat(FG, &st) == 0); source(); show(); }   // the in-game menu may change it too
    if (t - g_tl > 2.0) { g_tl = t; live_line(); }
}
void app_event(int ev) {
    if (ev >= PHONE_EV_PAGE(0) && ev < PHONE_EV_PAGE(NPAGES)) { g_page = ev - PHONE_EV_PAGE(0); show(); return; }
    int left = PHONE_EV_IS_LEFT(ev); if (left) ev &= ~PHONE_EV_LEFT;   // Left steps back; Right and Cross forward
    static const int row_ev[MAXROWS] = {EV_MV_ROW0, EV_MV_ROW1, EV_MV_ROW2, EV_MV_ROW3, EV_MV_ROW4, EV_MV_ROW5, EV_MV_ROW6, EV_MV_ROW7, EV_MV_ROW8};
    int idx[MAXROWS], n = fresh() ? page_rows(idx) : 0;
    for (int i = 0; i < n; i++) if (ev == row_ev[i]) {
        if (idx[i] == STYLE_ROW) { int s = (style() + (left ? NSTYLES - 1 : 1)) % NSTYLES; set_style(s); phone_log("menu style -> %s", STYLES[s]); show(); return; }
        const struct mrow *r = &g_r[idx[i]];
        if (has(r, 'g') || has(r, 'i') || !r->npick) { if (r->help[0]) { snprintf(g_help, sizeof g_help, "%s", r->help); g_help_t = g_now; show(); } return; }
        if (g_mirror) { send_cmd(r, left ? -1 : 1); show(); return; }
        const struct lrow *l = local_row(r->id); if (!l) return;
        int m = r->npick, v = r->cur >= m ? (left ? m - 1 : 0) : (r->cur + (left ? m - 1 : 1)) % m;
        lset(l, v); phone_log("switches: %s -> %s", l->id, l->o[v].label); source(); show(); return;
    }
}
