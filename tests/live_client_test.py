"""Verify the stock SDK client's negotiated picture and controller transport."""

import argparse
from pathlib import Path
import subprocess
import tempfile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cc", default="clang")
    args = parser.parse_args()
    runtime = Path(__file__).resolve().parents[1] / "sdk/runtime"
    source = (runtime / "client.c").read_text(encoding="utf-8")

    def between(start, end):
        return source[source.index(start):source.index(end)]

    client = "\n".join((
        between("#ifndef PHONE_LIVE_OPTIONS", "_Static_assert(sizeof APP_SLUG"),
        between("#ifdef APP_ICON_GLYPH", "_Static_assert(PHONE_LIVE_PAGE == -1 || (APP_SINGLE"),
        between("int phone_live(void)", "// ---- the host link ----"),
        between("static void send_reg(void)", "static void send_screen(void)"),
        between("// phone_picture():", "static void send_values(int all)"),
        between("static void rx(void)", "int main(void)"),
    ))
    harness = r'''
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include "proto.h"
#include "phone.h"
#include "pad_input.h"

#define APP_SLUG "demo"
#define APP_NAME "Demo"
#define APP_VERSION "1"
#define APP_GLYPH 0
#define APP_NEVENTS 0
#define APP_NPICS 2
#define APP_NPAGES 1
#define APP_TABS 0
#define APP_CARD 0
#define APP_CARD_ART 0
#define APP_TAGGED 0
#define APP_SINGLE 1
#define APP_REQ_HOST (-1)
#define MSG_DONTWAIT 0

static const uint32_t APP_EVENT_HASH[1], g_psz[] = {4}, g_scrsize = 4;
static const char *APP_EVENTS[1];
static const uint8_t original[65536] = {11};
#ifndef APP_ICON_GLYPH
static const uint8_t art[4096] = {22};
#endif
static const struct {
    uint64_t key;
    unsigned size, w, h, fmt;
    const uint8_t *data;
} APP_PICS[] = {{1, sizeof original, 256, 256, 0x62, original},
#ifdef APP_ICON_GLYPH
                {2, sizeof original, 256, 256, 0x62, original}};
#else
                {2, sizeof art, 64, 64, 0x62, art}};
#endif
static int g_needs, g_reg, g_live, g_focused, g_shown, g_screen_ok, g_capsknown, g_gameknown, g_game, g_sock, g_evs;
static unsigned g_unmet, g_tdirty[1];
static uint32_t g_token = 123, g_app_id, g_caps, g_picture_acks;
static double now = 3, g_acked, g_live_retry;
static struct fb_pad_input g_pad;
static struct ph_reg registration;
static unsigned chunks, legacy_sleeps, burst_sleeps, last_generation, last_first_byte;
static uint8_t received[512];
static size_t received_size;

double phone_now(void) { return now; }
static void L(const char *fmt, ...) { (void)fmt; }
static uint32_t build_id(void) { return 0; }
static void send_screen(void) { abort(); }
static void send_values(int all) { (void)all; }
void phone_require(int i, int met) { (void)i; (void)met; }
static void screen_tick(double t) { (void)t; }
static void note_repeat(int event) { (void)event; }
static void links(int event) { (void)event; }
void app_event(int event) { (void)event; }
static void hdr(struct ph_hdr *h, int type, size_t len) {
    *h = (struct ph_hdr){ .type = type, .len = (uint16_t)len, .token = g_token, .ver = PH_VER, .slug = APP_SLUG };
}
static void tx(const void *p, size_t n) {
    const struct ph_hdr *h = p;
    assert(h->len == n);
    if (h->type == PH_REG) {
        assert(n == sizeof registration);
        memcpy(&registration, p, n);
    } else {
        const struct ph_pic *pic = p;
        assert(h->type == PH_PIC && pic->idx < APP_NPICS && ph_pic_chunk_valid(pic, n, APP_PICS[pic->idx].size));
        if (!pic->off && !pic->idx) {
            assert(pic->flags == ((PHONE_LIVE_PAGE >= 0 && pic->gen) ? PH_PIC_LIVE : 0));
            last_generation = pic->gen;
            last_first_byte = pic->data[0];
        }
        chunks++;
    }
}
static void usleep(int us) {
    assert(us == 300 || us == 750);
    legacy_sleeps += us == 300;
    burst_sleeps += us == 750;
}
static ssize_t recv(int fd, void *p, size_t cap, int flags) {
    (void)fd; (void)flags;
    if (!received_size) return -1;
    assert(received_size <= cap);
    size_t size = received_size;
    memcpy(p, received, size);
    received_size = 0;
    return (ssize_t)size;
}
''' + client + r'''
static void deliver(const void *packet, size_t n) {
    assert(n <= sizeof received);
    memcpy(received, packet, n);
    received_size = n;
    rx();
}
static void ack(uint32_t caps, uint32_t pics) {
    struct ph_ack ack = {.app_id = 42, .caps = caps, .pics = pics, .live = 1, .have_screen = 1, .shown = !!(caps & PH_CAP_LIVE_VISIBLE)};
    hdr(&ack.h, PH_ACK, sizeof ack);
    deliver(&ack, sizeof ack);
    assert(g_app_id == 42);
}
static void pad(uint32_t sequence, uint16_t held, int active) {
    struct ph_pad p = {.sequence = sequence, .held = held, .active = active};
    hdr(&p.h, PH_PAD, sizeof p);
    deliver(&p, sizeof p);
}
static void test_legacy(void) {
    uint16_t held, pressed;
    ack(PH_CAP_LIVE_PAGE | PH_CAP_LIVE_VISIBLE | PH_CAP_PAD, 3);
    assert(!phone_live_picture_supported() && !phone_live_picture_visible());
    pad(1, 5, 1);
    assert(!phone_pad_state(&held, &pressed) && !held && !pressed);
    assert(!phone_picture(0, original, sizeof original));
    pics_tick(now);
    assert(chunks == 16 && legacy_sleeps == 16 && !burst_sleeps && last_generation == 1);
    pics_tick(now + .2);
    assert(chunks == 16);
    pics_tick(now + .5);
    assert(chunks == 32 && legacy_sleeps == 32 && !burst_sleeps && last_generation == 1);
    assert(!phone_picture(0, NULL, 0));
}
static void test_live(void) {
    const uint32_t base = PH_CAP_EXT | PH_CAP_SHOWN | PH_CAP_LIVE | PH_CAP_COMMIT | PH_CAP_COMMIT_64K;
    const uint32_t caps = base | PH_CAP_LIVE_PAGE | PH_CAP_LIVE_VISIBLE | PH_CAP_PAD;
    uint16_t held, pressed;
    struct ph_ack old = {.caps = 15, .pics = 3, .live = 1, .have_screen = 1};
    hdr(&old.h, PH_ACK, PH_ACK_V5);
    deliver(&old, PH_ACK_V5);
    assert(phone_shown() == -1 && !phone_live_picture_supported());
    ack(base, 3);   // a host with live rings but no foreground pages
    assert(!phone_live_picture_supported() && !phone_live_picture_visible());
    assert(!phone_picture(0, original, sizeof original));
    pics_tick(now);
    assert(!chunks);
    pad(1, PHONE_PAD_CROSS, 1);
    assert(!phone_pad_state(&held, &pressed) && !held && !pressed);
    ack(caps, 0);
    assert(phone_live_picture_supported() && phone_live_picture_visible());
    phone_sync_frames(3);
    assert(g_sync == 2 && !g_frames);   // only the other slot can join a commit
    assert(chunks == 17 && legacy_sleeps == 17 && !last_generation && last_first_byte == 11);
    static uint8_t frame[sizeof original];
    for (unsigned i = 0; i < 300; i++) {
        frame[0] = (uint8_t)i;
        assert(!phone_picture(0, frame, sizeof frame));
        pics_tick(now);
    }
    assert(chunks == 17 && !g_pgen[0]);   // queued replacements consume no generations
    ack(caps, 3);
    assert(!phone_picture(0, NULL, 0));
    pics_tick(now);
    assert(chunks == 17 && !g_pgen[0]);
    assert(!phone_picture(0, frame, sizeof frame));
    pics_tick(now);
    assert(chunks == 33 && burst_sleeps == 3 && last_generation == 1 && last_first_byte == frame[0]);
    now += .02; pics_tick(now);
    assert(chunks == 33);
    now += .03; pics_tick(now);
    assert(chunks == 49 && burst_sleeps == 6 && last_generation == 1);
    pad(10, 0x0101, 1);
#if PHONE_LIVE_PAD
    assert(phone_pad_state(&held, &pressed) && held == 0x0101 && pressed == held);
    pad(11, 0x0101, 1);
    pad(10, 0x0200, 1);
    assert(phone_pad_state(&held, &pressed) && held == 0x0101 && !pressed);
    pad(12, 0, 1);
    pad(13, PHONE_PAD_SQUARE | PHONE_PAD_OPTIONS, 1);
    pad(14, 0, 1);
    assert(phone_pad_state(&held, &pressed) && !held && pressed == (PHONE_PAD_SQUARE | PHONE_PAD_OPTIONS));
    assert(phone_pad_state(&held, &pressed) && !held && !pressed);
    pad(15, 0, 0);
    assert(!phone_pad_state(&held, &pressed) && !held && !pressed);
    pad(16, 1, 1);
    now += .20;
    assert(phone_live_picture_visible() && !phone_pad_state(&held, &pressed) && !held && !pressed);
#else
    assert(!g_pad.active && !phone_pad_state(&held, &pressed) && !held && !pressed);
    now += .20;
#endif
    now += .20;
    assert(!phone_live_picture_visible());
    ack(caps, 3);
    pad(17, PHONE_PAD_CROSS, 1);
    struct ph_event event = {.ev = PH_EV_PAGE};
    hdr(&event.h, PH_EVENT, sizeof event);
    deliver(&event, sizeof event);   // left page 1, even if its ACK is lost
    assert(!phone_live_picture_visible() && !g_pdata[0]);
    ack(caps, 3);
    assert(!phone_pad_state(&held, &pressed) && !held && !pressed);
    ack(base | PH_CAP_LIVE_PAGE | PH_CAP_PAD, 3);
    assert(!g_pdata[0] && !phone_live_picture_visible());
    assert(!phone_picture(0, frame, sizeof frame));
    pics_tick(now);
    assert(chunks == 49);
    struct ph_hdr reset;
    hdr(&reset, PH_RESET, sizeof reset);
    deliver(&reset, sizeof reset);
    assert(!phone_live_picture_supported() && !g_pdata[0] && !g_pgen[0]);
}
int main(void) {
    send_reg();
#ifdef APP_ICON_GLYPH
    assert((registration.flags & PH_REG_ICON) && registration.pad[0] == APP_GLYPH && registration.glyph == APP_ICON_GLYPH);
    assert(phone_picture(1, original, sizeof original) == -1 && phone_frame(1, original, sizeof original) == -1);
    return 0;
#else
    assert(!(registration.flags & PH_REG_ICON));
#endif
    assert((!!(registration.flags & PH_REG_LIVE_PAGE)) == (PHONE_LIVE_PAGE >= 0));
    assert((!!(registration.flags & PH_REG_LIVE_PAD)) == (PHONE_LIVE_PAGE >= 0 && PHONE_LIVE_PAD));
#if PHONE_LIVE_PAGE >= 0
    assert(!!(registration.flags & PH_REG_OPTIONS) == (PHONE_LIVE_PAD && PHONE_LIVE_OPTIONS));
    assert(registration.live_page == PHONE_LIVE_PAGE);
#endif
    g_needs = 1;
    send_reg();
    assert(!(registration.flags & (PH_REG_LIVE_PAGE | PH_REG_LIVE_PAD | PH_REG_OPTIONS)));
    g_needs = 0;
    if (PHONE_LIVE_PAGE < 0) test_legacy(); else test_live();
    assert(g_evs == (PHONE_LIVE_PAGE < 0 ? 0 : 3));   // shown, page, hidden
    puts("FruitBasket client negotiation and picture transport passed");
    return 0;
}
'''
    with tempfile.TemporaryDirectory() as directory:
        work = Path(directory)
        test_source = work / "live_client.c"
        test_source.write_text(harness, encoding="utf-8")
        for page, pad, extra in ((-1, 0, []), (1, 0, []), (1, 1, []), (1, 1, ["-DAPP_ICON_GLYPH=12"]),
                                 (1, 1, ["-DPHONE_LIVE_OPTIONS=1"]), (1, 0, ["-DPHONE_LIVE_OPTIONS=1"])):
            executable = work / f"client-{page}-{pad}.exe"
            subprocess.run([
                args.cc, "-std=c11", "-Wall", "-Wextra", "-Werror", f"-DPHONE_LIVE_PAGE={page}",
                f"-DPHONE_LIVE_PAD={pad}", *extra,
                "-I", str(runtime), str(test_source), "-o", str(executable),
            ], check=True)
            subprocess.run([str(executable)], check=True)


if __name__ == "__main__":
    main()
