"""The first phone open of a game: phoned's grid code (sdk/runtime/host.c grid_learn, grid_tick, pages_take,
pages_pending) and first_open.h, compiled against a made-up game memory and a fake notify cave that serves each
allocation request on the next step.

Checks that the first list is published once, with the final page split and the painted icons' ids, and the
fallbacks: page 2 never ready, an icon that fails, phoned/no_fast_setup (the lazy path as before), a later open.

Usage: python tests/first_open_test.py [--cc clang]
No game files, PS5 calls or game addresses are used.
"""
import argparse
import os
import re
import subprocess
import tempfile
from pathlib import Path

p = argparse.ArgumentParser()
p.add_argument('--cc', default='clang')
args = p.parse_args()
root = Path(__file__).resolve().parents[1]
host = (root / 'sdk/runtime/host.c').read_text(encoding='utf-8')


def cut(start, end):
    a = host.index(start)
    return host[a:host.index(end, a)]


decls = cut('#include "first_open.h"', 'static void grid_learn(')
learn = cut('static void grid_learn(', 'static uint64_t handle_entry(')
grid = cut('static int grid_before(', '// ---- list rows')
pages = cut('static int pages_take(const int *ord, int no) {', 'static void pages_alloc(')

harness = r'''
#include <assert.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include "home_pages.h"
#define PH_MAXAPPS 8
#define MRETRY 5
#define MRETRY_S 5.0
#define GAME_MAX 32
#define ICON_BASE 0x1400u
#define HEAP_LO 0xf000000000ull
#define HEAP_HI 0xf100000000ull
static int heap(uint64_t p) { return p >= HEAP_LO && p < HEAP_HI; }
// ---- made-up game memory: a sparse byte map (control block and heap alike) ----
#define CTL 0x8073e000ull
#define AREQ (CTL + 0xf80)
#define ATYPE (CTL + 0xf88)
#define ANAME (CTL + 0xf90)
#define AZERO (CTL + 0xfa8)
#define AINIT (CTL + 0xfb0)
#define ASEL (CTL + 0x1058)
#define TREQ (CTL + 0x500)
#define HSLOT3 (CTL + 0x750)
#define GREQ (CTL + 0x700)
#define GCNT (CTL + 0x704)
#define GLTY (CTL + 0x720)
#define GITY (CTL + 0x738)
#define GLAST (CTL + 0x748)
#define GTAB (CTL + 0x340)
#define GN (CTL + 0x3c0)
#define GGEN (CTL + 0x3c8)
#define NB 65536
static struct { uint64_t a; uint8_t v, used; } M[NB];
static unsigned slot_of(uint64_t a) { unsigned h = (unsigned)((a * 0x9e3779b97f4a7c15ull) >> 48) % NB;
    while (M[h].used && M[h].a != a) h = (h + 1) % NB; return h; }
static void mem_clear(void) { memset(M, 0, sizeof M); }
static int dr(uint64_t a, void *out, size_t n) { for (size_t i = 0; i < n; i++) { unsigned h = slot_of(a + i); ((uint8_t *)out)[i] = M[h].used ? M[h].v : 0; } return 0; }
static int dw(uint64_t a, const void *in, size_t n) { for (size_t i = 0; i < n; i++) { unsigned h = slot_of(a + i); M[h].a = a + i; M[h].used = 1; M[h].v = ((const uint8_t *)in)[i]; } return 0; }
static uint64_t rq(uint64_t a) { uint64_t v; dr(a, &v, 8); return v; }
static uint32_t rdw(uint64_t a) { uint32_t v; dr(a, &v, 4); return v; }
static int w32(uint64_t a, uint32_t v) { return dw(a, &v, 4); }
static int w64(uint64_t a, uint64_t v) { return dw(a, &v, 8); }
// ---- phoned's state the grid code uses ----
struct app { int used, ready; uint32_t id; char slug[24], name[32]; };
static struct app A[PH_MAXAPPS];
static uint64_t g_gobj, g_goff, g_gity, g_gbty;
struct gobj { uint32_t id; uint64_t item_e, box_e; };
static struct gobj GO[32]; static int g_ngo;
static int g_gdirty, g_gbusy, g_gretry; static double g_gfail;
static int g_live = 1; static int live(void) { return g_live; }
static void waiting(const char *what, double since, double t) { (void)what; (void)since; (void)t; }
static char logs[64][160]; static int nlog;
static void L(const char *f, ...) { va_list ap; va_start(ap, f); char b[160]; vsnprintf(b, sizeof b, f, ap); va_end(ap);
    puts(b); if (nlog < 64) strcpy(logs[nlog++], b); }
static int logged(const char *s) { for (int i = 0; i < nlog; i++) if (strstr(logs[i], s)) return 1; return 0; }
static uint64_t handle_entry(uint64_t slot) { uint32_t h = rdw(slot); return h ? 0xf0e0000000ull + h * 8 : 0; }
// the page side (pages_tick's state)
static int g_pglayout, g_pgst, g_pgrun, g_pggame, g_pgcap = HP_CAP, g_pgn2, g_pgpage = 1, g_pgslot[HP_SLOTS];
'''
harness += decls + learn
harness += r'''
static int icon_coming[PH_MAXAPPS];
static int pages_take(const int *ord, int no);
'''
harness += grid + pages
harness += r'''
static int ot_icon_coming(int k) { return icon_coming[k] && A[k].id != ICON_BASE + (uint32_t)k; }
// ---- the notify cave: takes an allocation request on its next run ----
static uint32_t handles;
static void cave(void) {
    if (rdw(AREQ) != 1) return;
    uint32_t sel = rdw(ASEL); assert(sel == 2 || sel == 3);
    assert(rq(ATYPE) == (sel == 2 ? 0x80000001000ull : 0x80000002000ull));   // (the item's type, then the box's)
    w32(HSLOT3 + (sel == 3 ? 8 : 0), (++handles) << 4); w32(AREQ, 3);
}
static int publishes, last_n;
static void reset(int napps, int pagesl) {
    mem_clear(); memset(A, 0, sizeof A); memset(GO, 0, sizeof GO); memset(icon_coming, 0, sizeof icon_coming);
    g_ngo = 0; g_gdirty = 1; g_gbusy = 0; g_gretry = 0; g_gstate = 0; g_gpend = 0; g_inapp = 0; nlog = 0; handles = 0;
    g_gity = 0x80000001000ull; g_gbty = 0x80000002000ull; w64(ATYPE, 0x80000003000ull); w32(AREQ, 9);
    g_glgame = g_gheld = g_gshown = 0; g_open_t = 0; memset(&g_ghold, 0, sizeof g_ghold); g_fastoff = 0;
    g_pglayout = g_pgrun = pagesl; g_pgst = 0; g_pggame = 0; g_pgcap = HP_CAP; g_pgn2 = 0; g_pgpage = 1;
    for (int i = 0; i < HP_SLOTS; i++) g_pgslot[i] = -1;
    publishes = last_n = 0;
    for (int k = 0; k < napps; k++) { A[k].used = A[k].ready = 1; A[k].id = 0x1000 + 0x40 * (k + 1) + k;
        snprintf(A[k].slug, sizeof A[k].slug, "app%d", k); snprintf(A[k].name, sizeof A[k].name, "App %d", k); }
}
static void step(double t) {
    cave();
    uint32_t gen = rdw(GGEN), was = rdw(GREQ); int nl = nlog;
    grid_tick(t);
    for (int i = nl; i < nlog; i++) { int n; if (sscanf(logs[i], "grid: %d app", &n) == 1) { publishes++; last_n = n; } }
    (void)gen; (void)was;
}
static int has_obj(uint32_t id) { return gobj_of(id) != NULL; }
// a made-up app list: n game apps (ids are name hashes), then `ours` of ours
static void make_list(int n, int ours) {
    uint64_t o = 0xf000100000ull, l = 0xf000200000ull, d = 0xf000300000ull;
    g_gobj = o; g_goff = 0x40; g_gity = g_gbty = 0;
    w64(o + 0x48, l);
    uint64_t lo[3] = {0x80000004000ull, d, (uint64_t)(n + ours)}; dw(l, lo, sizeof lo);
    w32(d + 8, 32); w64(d + 0x20, 0x80000002000ull);
    for (int i = 0; i < n + ours; i++) {
        uint64_t b = 0xf000400000ull + i * 0x100, it = 0xf000500000ull + i * 0x100;
        w64(d + 0x28 + i * 8, b); w64(b + 8, it); w64(it, 0x80000001000ull); w32(it + 8, i < n ? 0x9a000000u + i : 0x1000u + i);
    }
}
int main(void) {
    // 1. grid_learn counts the game's apps in the list it learns (ours past them don't count)
    reset(0, 1); make_list(14, 2); grid_learn(10);
    assert(g_gity == 0x80000001000ull && g_gbty == 0x80000002000ull && g_glgame == 14);
    reset(0, 1); make_list(3, 0); grid_learn(10);
    assert(!g_gity && !g_glgame);   // (not a list we know: nothing learnt)

    // 2. the first open with page 2: 7 apps, 5 with icons on their way. One list, the final split, icon ids only
    reset(7, 1); g_glgame = 14;
    for (int k = 0; k < 5; k++) icon_coming[k] = 1;
    double t = 0;
    for (; t < 1.5; t += 0.01) {
        if (t >= 0.3 && t < 0.31) for (int k = 0; k < 5; k++) { A[k].id = ICON_BASE + k; icon_coming[k] = 0; g_gdirty = 1; }
        if (t >= 0.5 && g_pgst != 6) { g_pgst = 6; g_gdirty = 1; }
        step(t);
    }
    assert(publishes == 1 && last_n == 2 && g_pgn2 == 5);
    for (int k = 0; k < 5; k++) assert(has_obj(ICON_BASE + k) && !has_obj(0x1000 + 0x40 * (k + 1) + k));   // no glyph objects for them
    assert(has_obj(A[5].id) && has_obj(A[6].id) && g_ngo == 7);
    assert(logged("the list waits for page 2 and icons") && !logged("stopped waiting"));
    assert(rdw(GN) == 2 && rdw(GREQ) == 1);

    // 3. page 2 never comes: as before after FO_HOLD_MAX (all 7 on page 1), then the split once it does come
    reset(7, 1); g_glgame = 14;
    for (t = 0; t < FO_HOLD_MAX - 0.1; t += 0.01) step(t);
    assert(publishes == 0 && g_ngo == 7);
    for (; t < FO_HOLD_MAX + 0.5; t += 0.01) step(t);
    assert(publishes == 1 && last_n == 7 && logged("stopped waiting after 3 s (page 2)"));
    g_pgst = 6; g_gdirty = 1; step(t += 0.01);
    assert(publishes == 2 && last_n == 2 && g_pgn2 == 5);

    // 4. an icon that fails (owntex gives up on it): its glyph's objects then, still one list
    reset(3, 0);
    icon_coming[0] = icon_coming[1] = 1;
    for (t = 0; t < 1; t += 0.01) {
        if (t >= 0.2 && t < 0.21) { A[0].id = ICON_BASE; icon_coming[0] = 0; g_gdirty = 1; }
        if (t >= 0.4 && t < 0.41) icon_coming[1] = 0;   // failed: stays on its glyph
        step(t);
    }
    assert(publishes == 1 && last_n == 3 && has_obj(ICON_BASE) && has_obj(A[1].id) && has_obj(A[2].id) && g_ngo == 3);

    // 5. an icon that never comes (the phone closed before it was taken): the glyph after FO_HOLD_MAX, as before
    reset(2, 0); icon_coming[0] = 1;
    for (t = 0; t < FO_HOLD_MAX + 0.5; t += 0.01) step(t);
    assert(publishes == 1 && last_n == 2 && has_obj(A[0].id) && logged("stopped waiting after 3 s (icons)"));

    // 6. phoned/no_fast_setup: the lazy path, a list per step, the split only once the G cave counted the game's apps
    reset(7, 1); g_fastoff = 1; g_glgame = 14;
    for (int k = 0; k < 5; k++) icon_coming[k] = 1;
    for (t = 0; t < 1.5; t += 0.01) {
        if (t >= 0.6 && t < 0.61) for (int k = 0; k < 5; k++) { A[k].id = ICON_BASE + k; icon_coming[k] = 0; g_gdirty = 1; }
        if (t >= 0.9 && g_pgst != 6) { g_pgst = 6; g_gdirty = 1; }
        step(t);
    }
    assert(publishes >= 3 && last_n == 7 && g_pgn2 == 0 && !logged("waits"));   // (GGAME not known: no split)
    assert(has_obj(0x1000 + 0x40 + 0) && has_obj(ICON_BASE));                    // glyph objects first, then the icon's
    g_pggame = 14; g_gdirty = 1; step(t += 0.01);
    assert(last_n == 2 && g_pgn2 == 5);

    // 7. a later open: everything there, an app registers: shown at once (nothing to wait for)
    reset(2, 1); g_glgame = 14; g_pgst = 6;
    for (t = 0; t < 0.2; t += 0.01) step(t);
    assert(publishes == 1 && last_n == 2);
    A[2].used = A[2].ready = 1; A[2].id = 0x1000 + 0x40 * 3 + 2; strcpy(A[2].slug, "late"); strcpy(A[2].name, "Late");
    for (t = 0.2; t < 0.3; t += 0.01) step(t);
    assert(publishes == 2 && last_n == 2 && g_pgn2 == 1);   // (16 - 14 = 2 on page 1, the third on page 2)

    // 8. after the game's first list nothing waits: an icon on its way later (a new app, a manager reset) as before
    reset(1, 0);
    for (t = 0; t < 0.1; t += 0.01) step(t);
    assert(publishes == 1 && g_gshown);
    A[1].used = A[1].ready = 1; A[1].id = 0x1000 + 0x80 + 1; strcpy(A[1].slug, "new"); strcpy(A[1].name, "New"); icon_coming[1] = 1;
    for (t = 0.1; t < 0.3; t += 0.01) step(t);
    assert(publishes == 2 && last_n == 2 && has_obj(A[1].id) && !logged("waits"));

    // 9. pages_pending: only while page 2 is wanted and not ready (or the game's count unknown)
    g_pglayout = g_pgrun = 1; g_pgst = 6; g_pggame = 0; g_glgame = 0; assert(pages_pending());
    g_glgame = 14; assert(!pages_pending());
    g_pgst = 9; g_glgame = 0; assert(!pages_pending());
    g_pgst = 0; g_pgrun = 0; assert(!pages_pending());
    puts("first open ok");
    return 0;
}
'''

fo = r'''
#include <assert.h>
#include <stdio.h>
#include "first_open.h"
int main(void) {
    struct fo_hold h = {0};
    assert(!fo_hold(&h, 0, 1, 3));                       // nothing to wait for
    assert(fo_hold(&h, 1, 1, 3) && fo_hold(&h, 1, 3.9, 3));
    assert(!fo_hold(&h, 1, 4.1, 3) && h.expired);        // at most `max`
    assert(!fo_hold(&h, 1, 5, 3));                       // stays let go while the condition lasts
    assert(!fo_hold(&h, 0, 6, 3) && !h.expired);         // cleared: a later one is held again
    assert(fo_hold(&h, 1, 7, 3));
    struct fo_fast f = {0};
    assert(!fo_fast(&f, 0, FO_FAST_S));
    fo_seen(&f, 0, 1); assert(!fo_fast(&f, 1.1, FO_FAST_S));    // no change: no fast polls (a fresh control block)
    fo_seen(&f, 1, 2); assert(fo_fast(&f, 2.2, FO_FAST_S));      // a request posted
    fo_seen(&f, 1, 2.6); assert(!fo_fast(&f, 2.6, FO_FAST_S));   // not taken for a while (the phone closed): slow again
    fo_seen(&f, 3, 2.7); assert(fo_fast(&f, 2.8, FO_FAST_S));    // taken
    assert(!fo_fast(&f, 1.0, FO_FAST_S));                        // (a clock that went back)
    fo_forget(&f); assert(!fo_fast(&f, 2.8, FO_FAST_S));
    puts("ok");
    return 0;
}
'''

with tempfile.TemporaryDirectory(dir=os.environ.get('TMPDIR')) as d:
    for name, src in (('fo', fo), ('first_open', harness)):
        c, exe = os.path.join(d, name + '.c'), os.path.join(d, name)
        open(c, 'w').write(src)
        subprocess.check_call([args.cc, '-std=gnu11', '-O1', '-Wall', '-Werror', '-Wno-unused-function', '-Wno-unused-variable',
                               '-Wno-unused-but-set-variable', '-I', str(root / 'sdk/runtime'), c, '-o', exe])
        out = subprocess.check_output([exe]).decode()
        assert out.strip().endswith('ok'), out

# phoned wiring: the switch, the poll, the hold and the resets
assert '#define FASTOFF PDIR "/no_fast_setup"' in host
assert re.search(r'poll\(&pf, 1, .*fo_fast\(&g_ffast', host)
assert 'fo_seen(&g_ffast, rdw(AREQ), t)' in host
assert host.count('memset(&g_ghold, 0, sizeof g_ghold); fo_forget(&g_ffast);') == 2   # a new game, the models freed
assert 'g_open_t = phone_now()' in host
own = (root / 'sdk/runtime/owntex.c').read_text()
assert 'static int ot_icon_coming(int k)' in own
# no cave or control-block change: the first open runs on the caves as they were
for asm in ('nt.asm', 'pp.asm', 'g.asm', 'wk.asm', 'ctl.inc'):
    assert 'no_fast_setup' not in (root / 'sdk/runtime' / asm).read_text()
print('first open ok')
