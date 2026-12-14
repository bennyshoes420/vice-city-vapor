#!/usr/bin/env python3
"""Run phoned's picture paint and release code (host.c pic_paint .. pics_release) on simulated textures: a texture is
restored only while it still holds what phoned last painted; a failed write is painted again. Run from the repo root.
(After Bentley734's test in PR #4, adapted to 0.2.0's picture code.)"""
import os, subprocess, sys
host = open('sdk/runtime/host.c').read()
pic = host[host.index('struct pic {'):host.index('} pic[PH_MAXPICS]')] + '};'
functions = host[host.index('static int pic_paint('):host.index('static void launch_note(')]
stubs = r'''
#define PH_MAXAPPS 2
#define PH_MAXPICS 1
#define PH_CHUNK 4096
static struct app { int used, npics, live_picture, shown; char slug[24]; struct pic pic[1]; } A[PH_MAXAPPS];
enum { SIZE = 8192 };
static const uint64_t backing[] = {0x100000, 0x200000};
static uint8_t pixels[2][SIZE];
static unsigned active, writes, write_failure;
static uint64_t texture = 1;
static int g_pid = 1, g_picnow, g_active = -1;
static double g_now;
static double phone_now(void) { return g_now; }
#define L(...) (printf(__VA_ARGS__), putchar('\n'))
static int live(void) { return 1; }
static uint64_t rq(uint64_t a) { (void)a; return 0; }
static int txp(uint64_t p) { (void)p; return 0; }
static void tex_probe(void) {}
static int pic_shared(uint64_t key) { return key == 2; }
static struct pic *pic_other(uint64_t key, const struct app *except) {
    for (int i = 0; i < PH_MAXAPPS; i++) if (&A[i] != except && A[i].used && A[i].npics && A[i].pic[0].key == key) return &A[i].pic[0];
    return NULL; }
static int pic_painted_by_other(const struct pic *p, const uint8_t first[16]) { (void)p; (void)first; return 0; }
static int tex_taken(uint64_t tex, const struct pic *self) { (void)tex; (void)self; return 0; }
static uint64_t tex_find(const struct pic *p) { (void)p; return texture; }
static int tex_check(uint64_t tex, const struct pic *p, uint64_t *mem) { (void)p; if (tex != texture) return 0; *mem = backing[active]; return 1; }
static int dr(uint64_t mem, void *dst, size_t n) { assert(mem >= backing[active] && mem - backing[active] + n <= SIZE); memcpy(dst, pixels[active] + (mem - backing[active]), n); return 0; }
static int dw(uint64_t mem, const void *src, size_t n) {
    assert(mem == backing[active] && n == SIZE); writes++;
    if (write_failure) { memcpy(pixels[active], src, n / 2); return -1; }
    memcpy(pixels[active], src, n); return 0; }
static int dw_pixels(uint64_t mem, const void *src, size_t n) { return dw(mem, src, n); }
static int dr_pixels(uint64_t mem, void *dst, size_t n) { return dr(mem, dst, n); }
static int w32(uint64_t a, uint32_t v) { (void)a; (void)v; return -1; }
static int gm_get(int k, uint64_t *va, uint64_t *entry) { (void)k; (void)va; (void)entry; return -1; }
static void gm_entry_lost(int k) { (void)k; }
static int gm_busy(void) { return 0; }
'''
cases = r'''
static struct pic *add(int slot, uint64_t key, uint8_t value) {
    A[slot].used = A[slot].npics = 1; struct pic *p = &A[slot].pic[0];
    memset(p, 0, sizeof *p); p->key = key; p->size = SIZE; p->done = 1; p->data = malloc(SIZE); memset(p->data, value, SIZE); return p; }
static void tick(void) { g_now += 6; g_picnow = 1; pics_tick(g_now); }
int main(void) {
    memset(pixels, 0x11, sizeof pixels);
    struct pic *p = add(0, 1, 0x22); tick();
    assert(writes == 1 && p->painted[0] && p->orig && pixels[0][100] == 0x22);
    pics_release(&A[0]); assert(writes == 2 && pixels[0][100] == 0x11);              /* ours: restored */

    p = add(0, 1, 0x22); tick();
    pixels[0][101] = 0x44;                                                            /* the game put something else there */
    pics_release(&A[0]); assert(writes == 3 && pixels[0][101] == 0x44);              /* not restored */

    memset(pixels, 0x11, sizeof pixels);
    p = add(0, 1, 0x22); tick(); texture++;                                           /* the key maps another texture now */
    pics_release(&A[0]); assert(writes == 4 && pixels[0][100] == 0x22);

    memset(pixels, 0x11, sizeof pixels);
    p = add(0, 1, 0x22); tick(); active = 1; memset(pixels[1], 0x11, SIZE);           /* the game reloaded it elsewhere (its own image again) */
    tick(); assert(writes == 6 && pixels[1][100] == 0x22);                            /* painted there too */
    pics_release(&A[0]); assert(writes == 7 && pixels[1][100] == 0x11);              /* the game's pixels back there */

    memset(pixels, 0x11, sizeof pixels); active = 0;
    p = add(0, 1, 0x22); write_failure = 1; tick();
    assert(writes == 8 && !p->painted[0] && p->repaint);                              /* half written */
    write_failure = 0; tick(); assert(writes == 9 && p->painted[0] && !p->repaint && pixels[0][SIZE - 1] == 0x22);   /* painted again */
    pics_release(&A[0]); assert(writes == 10 && pixels[0][SIZE - 1] == 0x11);

    p = add(0, 1, 0x22); write_failure = 1; tick(); write_failure = 0;
    pics_release(&A[0]); assert(writes == 11 && pixels[0][SIZE - 1] == 0x11 && pixels[0][0] == 0x22);   /* not ours whole: left */

    puts("picture_restore: all passed"); return 0;
}
'''
os.makedirs('tests/build', exist_ok=True)
src = '#include <assert.h>\n#include <stdio.h>\n#include <stdlib.h>\n#include <string.h>\n#include <stdint.h>\n#include "sha256.h"\n' + pic + stubs + functions + cases
open('tests/build/picture_restore_test.c', 'w').write(src)
subprocess.check_call(['cc', '-std=c11', '-Wall', '-Wno-unused-function', '-Isdk/runtime', '-o', 'tests/build/picture_restore_test', 'tests/build/picture_restore_test.c'])
sys.exit(subprocess.call(['tests/build/picture_restore_test']))
