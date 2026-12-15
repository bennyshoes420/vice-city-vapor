#!/usr/bin/env python3
"""Exercise the real host's foreground page, frame assembler and GPU rings."""

import os
from pathlib import Path
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[1]
RUNTIME = ROOT / "sdk/runtime"
HOST = (RUNTIME / "host.c").read_text(encoding="utf-8")


def host_part(start, stop):
    first = HOST.index(start)
    return HOST[first:HOST.index(stop, first)]


STUBS = r'''
static struct app A[PH_MAXAPPS];
static int g_options, g_active, g_inapp, g_vpage, g_pid = 1, g_picnow, g_focus, g_sock;
static int g_mstate, g_ust[2], g_mreg, writes, acks, no_ring;
static struct ph_ack ack;
enum { SIZE = 65536, ADDRESS = 0x10000, BUFFERS = 0x20000, RECORD = 0x50000,
       ENTRY = 0x50100, TEX = 0x50200, VDONE = 0x50300 };
static uint8_t memory[0x50400], *pixels = memory + ADDRESS;
static double now = 10;
static int live(void) { return 1; }
static int rows_cap(void) { return 0; }   /* (list rows: not this test's) */
static int ft_cap(void) { return 0; }     /* (game toasts: not this test's) */
static void tex_probe(void) {}
static double phone_now(void) { return now; }
static int pic_shared(uint64_t key) { return key == 2; }
static uint64_t tex_find(const struct pic *p) { (void)p; return TEX; }
static int tex_check(uint64_t tex, const struct pic *p, uint64_t *mem) { (void)p; *mem = ADDRESS; return tex == TEX; }
static int dr(uint64_t mem, void *out, size_t size) {
    assert(mem && mem + size <= sizeof memory);
    memcpy(out, memory + mem, size);
    return 0;
}
static int dw(uint64_t mem, const void *in, size_t size) {
    assert(mem && mem + size <= sizeof memory);
    ++writes;
    memcpy(memory + mem, in, size);
    return 0;
}
#define dw_pixels dw
static int w32(uint64_t mem, uint32_t value) { return dw(mem, &value, 4); }
static uint64_t rq(uint64_t mem) { uint64_t v; dr(mem, &v, 8); return v; }
static int txp(uint64_t p) { return p == RECORD; }
static int gm_get(int k, uint64_t *va, uint64_t *entry) {
    assert(k == 0); *va = BUFFERS; *entry = ENTRY; return no_ring;
}
static void gm_entry_lost(int k) { (void)k; }
static void *gobj_of(uint32_t id) { (void)id; return A; }
struct sockaddr { int unused; };
static int sendto(int fd, const void *data, size_t n, int flags, const struct sockaddr *to, size_t len) {
    (void)fd; (void)flags; (void)to; (void)len;
    assert(n == sizeof ack);
    memcpy(&ack, data, n);
    assert(ack.h.type == PH_ACK);
    ++acks;
    return (int)n;
}
static void send_event(struct app *a, int ev) { (void)a; (void)ev; }
static int g_vpid = 1, g_card = -1, g_isent[14], values[14];
static uint32_t g_vseq = 3;
static void set_int(int i, int32_t v) { values[i] = v; }
static void card_update(void) { abort(); }
static void lag_rx(void) {}
static struct { uint64_t fn; int slot; double retry; } g_warm;
static int gm_prepare(int k) { assert(!k); return 0; }
static int gm_busy(void) { return g_warm.fn != 0; }
#define L(...) ((void)printf(__VA_ARGS__), (void)putchar('\n'))
'''


CASES = r'''
static void picture(struct app *a, uint8_t generation, uint8_t color, unsigned chunks, int valid) {
    struct ph_pic packet = {.idx = 0, .gen = generation, .n = PH_CHUNK};
    if (generation && !a->legacy_page) packet.flags = PH_PIC_LIVE;
    if (generation && !a->live_picture) packet.flags |= PH_PIC_SYNC;
    memset(packet.data, color, sizeof packet.data);
    for (unsigned i = 0; i < PH_CHUNK; i += 16) packet.data[i] = valid ? 0x40 : 0;
    for (unsigned i = 0; i < chunks; ++i) {
        packet.off = i * PH_CHUNK;
        pic_chunk(a, &packet, sizeof packet);
    }
}

static uint8_t displayed(void) {
    uint64_t base = (uint32_t)rq(rq(TEX + 0x78)) << 8;
    assert(base >= ADDRESS && base + SIZE <= RECORD);
    assert(memory[base + 1] == memory[base + SIZE - 1]);
    return memory[base + 1];
}

static void run(int legacy, int fallback) {
    w32(TEX + 0x78, RECORD); w32(RECORD, ADDRESS >> 8);
    memset(pixels, 0x23, SIZE);
    g_lvfail = 0; no_ring = fallback; g_phoneseen = g_inapp = g_vpage = acks = writes = 0;
    struct app *a = &A[0];
    *a = (struct app){.used = 1, .ready = 1, .single = 1, .npics = 1};
    struct pic *p = &a->pic[0];
    *p = (struct pic){.key = 1, .w = 256, .h = 256, .fmt = 0x62, .size = SIZE,
                     .data = malloc(SIZE), .got = calloc(16, 1)};
    assert(p->data && p->got);
    struct ph_reg reg = {.flags = PH_REG_LIVE_PAD, .live_page = 2};
    live_page_register(a, &reg);
    assert(!a->live_picture && !a->live_pad);
    reg.flags = PH_REG_OPTIONS | (legacy ? 0x60 : PH_REG_LIVE_PAGE | PH_REG_LIVE_PAD);
    p->key = 2;
    live_page_register(a, &reg);
    assert(!a->live_picture && !a->live_pad);
    p->key = 1;
    live_page_register(a, &reg);
    assert(a->live_picture && a->live_pad && a->legacy_page == legacy);
    assert(a->live_options == !legacy);
    g_options = 1;
    picture(a, 0, 0x30, 16, 0);
    assert(!p->done);
    picture(a, 0, 0x31, 16, 1);
    pic_tick(0, 0);
    assert(p->done && writes == 1 && displayed() == 0x31);

    g_vpage = 2; g_inapp = 1;
    shown_tick();   // no phone event yet after takeover
    picture(a, 1, 0x32, 16, 1);
    live_tick(now);
    assert(!p->gen && writes == 1 && !acks);
    g_phoneseen = 1;
    shown_tick();
    assert(acks == 1 && ack.shown && ack.caps == (legacy ? 15u : 255u | PH_CAP_OPTIONS | PH_CAP_NATIVE | PH_CAP_HOOKW));
    g_options = 0;
    picture(a, 1, 0x32, 15, 1);
    live_tick(now);
    assert(!p->lnew && writes == 1);
    picture(a, 1, 0x32, 16, 1);
    picture(a, 2, 0x33, 16, 0);   // malformed frame leaves the complete one intact
    live_tick(now);
    assert(displayed() == 0x32 && live_owns(p) == !fallback);
    if (!fallback) assert(pixels[1] == 0x31);  // the ring left the registered image alone
    int before = writes;
    picture(a, 3, 0x34, 16, 1);
    picture(a, 4, 0x35, 16, 1);
    picture(a, 3, 0x34, 16, 1);
    live_tick(now + .005);
    assert(writes == before && p->lnew);
    live_tick(now + .035);
    assert(!p->lnew && displayed() == 0x35);

    picture(a, 5, 0x36, 15, 1);
    g_vpage = 0; shown_tick();   // another page in the same app
    assert(!live_owns(p) && !p->still && displayed() == 0x31 && acks == 2 && ack.shown);
    assert(ack.caps == (legacy ? 11u : 191u | PH_CAP_NATIVE | PH_CAP_HOOKW));
    g_vpage = 2; shown_tick();
    picture(a, 5, 0x36, 16, 1);   // old partial generation cannot finish after returning
    live_tick(now + .08);
    assert(displayed() == 0x31);
    picture(a, 6, 0x37, 16, 1);
    live_tick(now + .12);
    assert(displayed() == 0x37);
    live_tick(now + 2);   // idle, so even the ring has returned to the texture
    assert(!live_owns(p) && displayed() == 0x37);
    g_inapp = 0; shown_tick();
    assert(!ack.shown && !a->live_visible && displayed() == 0x31);
    pics_release(a);
    assert(displayed() == 0x23);
}

static void grid_icon(int video, int fallback) {
    w32(TEX + 0x78, RECORD); w32(RECORD, ADDRESS >> 8);
    memset(pixels, 0x23, SIZE);
    struct app *a = &A[video], *store = &A[1 - video];
    *store = (struct app){.used = 1, .ready = 1, .npics = 1, .slug = "fruitbasket"};
    *a = (struct app){.used = 1, .ready = 1, .single = 1, .npics = 1, .slug = "live_example"};
    for (int k = 0; k < 2; k++)
        A[k].pic[0] = (struct pic){.key = 1, .w = 256, .h = 256, .fmt = 0x62, .size = SIZE,
                                  .data = malloc(SIZE), .got = calloc(16, 1)};
    live_page_register(a, &(struct ph_reg){.flags = PH_REG_LIVE_PAGE});
    g_active = video; g_inapp = g_vpage = 0; g_phoneseen = 1;
    g_lvfail = 0; no_ring = fallback;
    picture(store, 0, 0x41, 16, 1);
    picture(a, 0, 0x31, 16, 1);
    pics_tick(++now);
    assert(displayed() == 0x41);

    g_inapp = 1; shown_tick(); pics_tick(now + .01);
    assert(displayed() == 0x31);
    picture(a, 1, 0x32, 16, 1);
    live_tick(now);
    assert(displayed() == 0x32 && live_owns(&a->pic[0]) == !fallback);
    g_inapp = 0; shown_tick();   // Video keeps grid focus
    pics_tick(now + .01);
    assert(displayed() == 0x41 && !memcmp(pixels, store->pic[0].data, SIZE));
    pics_tick(++now);
    assert(displayed() == 0x41);

    // Close before the first frame, part-way through a picture pass.
    g_inapp = 1; shown_tick(); pic_tick(video, 0);
    assert(displayed() == 0x31);
    g_inapp = 0; shown_tick(); pics_tick(now + .01);
    assert(displayed() == 0x41);

    if (!fallback) {   // an ordinary moving picture has no live-page restore on hide
        a->live_picture = 0;
        g_inapp = 1; shown_tick(); pics_tick(++now);
        assert(live_start(&a->pic[0]) && displayed() == 0x31);
        g_inapp = 0; shown_tick(); pics_tick(now + .01);
        assert(displayed() == 0x41 && !live_owns(&a->pic[0]));
    }
    pics_release(a); pics_release(store);
    assert(displayed() == 0x23);
}

static void static_icon(void) {
    struct app *a = &A[0];
    *a = (struct app){.used = 1, .ready = 1, .npics = 1};
    struct pic *p = &a->pic[0];
    *p = (struct pic){.icon = 1, .w = 256, .h = 256, .fmt = 0x62, .size = SIZE,
                     .data = malloc(SIZE), .got = calloc(16, 1)};
    picture(a, 0, 0x31, 16, 0);
    assert(!p->done);
    picture(a, 0, 0x32, 16, 1);
    assert(p->done && p->crc == crc32c(p->data, SIZE));
    int before = writes;
    picture(a, 0, 0x33, 16, 1);
    picture(a, 1, 0x34, 16, 1);
    pic_tick(0, 0);
    assert(p->data[1] == 0x32 && !p->live && !p->mem && before == writes);
    pics_release(a);
}

static void committed_frame(void) {
    struct app *a = &A[0];
    *a = (struct app){.used = 1, .shown = 1, .npics = 1};
    a->pic[0] = (struct pic){.key = 1, .size = SIZE, .data = malloc(SIZE), .got = calloc(16, 1)};
    picture(a, 0, 0x31, 16, 1);
    pic_tick(0, 0);
    struct ph_commit c = {.h.type = PH_COMMIT, .seq = 7, .iv = {42}, .gen = {1}};
    commit_receive(a, &c, now);
    picture(a, 1, 0x41, 15, 1);
    commit_submit(a, now);
    assert(a->waiting && !a->flip && !values[0]);
    picture(a, 1, 0x41, 16, 1);
    commit_submit(a, now);
    assert(a->flip && a->primed && values[0] == 42);
    picture(a, 2, 0x42, 16, 1);   // next frame must leave the submitted one alone
    memset(g_isent, 1, sizeof g_isent);
    g_flipms = 5;
    commit_flip(a, now + .001);
    assert(a->flip && displayed() == 0x31);
    w32(VDONE, g_vseq);
    commit_flip(a, now + .002);
    assert(a->flip && displayed() == 0x31);
    commit_flip(a, now + .008);
    assert(!a->flip && !a->forced && displayed() == 0x41);
    pics_release(a);
    assert(displayed() == 0x23);
    puts("64K picture and values: waited for complete frame, VDONE and flipms");
}

int main(void) {
    run(0, 0);
    run(0, 1);
    run(1, 0);
    static_icon();
    committed_frame();
    grid_icon(0, 0);
    grid_icon(1, 1);
    puts("live picture: foreground, complete frames, pacing and restoration passed");
    return 0;
}
'''


source = '''
#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <time.h>
#include "proto.h"
#include "sha256.h"
struct sockaddr_in { unsigned unused; };
''' + host_part("struct app {", "static struct app A") + STUBS + host_part(
    "static uint32_t crc32c(", "static int game_build_ok(") + host_part(
    "static int live_page_visible(", "// ---- pictures:") + host_part(
    "static void live_page_register(", "// A write that fails part-way") + host_part(
    "static int pic_paint(", "static void launch_note(") + host_part(
    "static int pic_gen_newer(", "// ---- code space for payloads") + host_part(
    "#define ISLOT(", "\n") + "\n" + host_part(
    "static struct ring *commit_ring(", "// CODEW (fbcode.h") + host_part(
    "#define COMMIT_WAIT", "static void net_poll(") + host_part(
    "static int g_phoneseen;", "// Grid focus while an app is open:") + CASES

with tempfile.TemporaryDirectory() as temp:
    directory = Path(temp)
    src = directory / "live_picture_test.c"
    src.write_text(source, encoding="utf-8")
    executable = directory / ("live_picture_test.exe" if os.name == "nt" else "live_picture_test")
    subprocess.run([os.environ.get("CC", "cc"), "-std=c11", "-Wall", "-Wextra", "-Werror", "-Wno-unused-function",
                    "-I", str(RUNTIME), "-o", str(executable), str(src)], check=True)
    subprocess.run([str(executable)], check=True)
