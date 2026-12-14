#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>

#include "phone.h"
#include "proto.h"

struct sockaddr { int unused; };
struct app { struct sockaddr addr; char slug[24]; uint32_t token; int used, visible, live_pad, live_options; double heard; };
static struct app A[PH_MAXAPPS];
static int g_active, g_held, g_pid = 1, g_sock;
static int packets, samples, unreadable;
static double now = 1;
static uint16_t buttons;
static struct ph_pad latest, prior;
static int g_options, g_focus;
#define OPT_CTL 0x6d0
struct ctlt { uint64_t beat, sample; uint32_t session, spare[68], game; };
_Static_assert(offsetof(struct ctlt, game) == 0x7f4 - OPT_CTL, "SESSION");
#define CTL_AT 0x8073e000ul   /* the cave's movabs: the control block at its real address (mapped in main) */
#define ctl (*(struct ctlt *)(CTL_AT + OPT_CTL))
static uint32_t pad[16] __attribute__((section(".pad"), aligned(8)));
extern int update(uint32_t *pad, unsigned ax, unsigned edx, unsigned ecx);
static int w64(uint64_t addr, uint64_t beat) {
    assert(addr == OPT_CTL);
    ctl.beat = beat;
    return 0;
}

static double phone_now_test(void) { return now; }
static int live_page_visible(const struct app *a) { return a->used && a->visible && g_pid > 0; }
static int dr(uint64_t addr, void *dst, size_t size) {
    if (addr == OPT_CTL + 8) {
        assert(size == 8);
        memcpy(dst, &ctl.sample, size);
        return 0;
    }
    assert(addr == 0xe463660);
    assert(size == sizeof(uint32_t));
    ++samples;
    if (unreadable) return -1;
    uint32_t game_word = ((buttons & 0xffu) << 8) | (buttons >> 8);
    memcpy(dst, &game_word, size);
    return 0;
}
static int sendto(int sock, const void *bytes, size_t len, int flags, const struct sockaddr *peer, size_t peer_len) {
    assert(sock == g_sock && !flags && peer_len == sizeof A[0].addr);
    assert(peer == &A[0].addr || peer == &A[1].addr);
    assert(len == sizeof latest);
    prior = latest;
    memcpy(&latest, bytes, len);
    assert(latest.h.type == PH_PAD && latest.h.ver == PH_VER && latest.h.len == sizeof latest);
    assert(latest.sequence == (uint32_t)(packets + 1));
    ++packets;
    return (int)len;
}

#define phone_now phone_now_test
#include "foreground_pad.h"

static void tick(void) {
    now += .005;
    foreground_pad_tick();
}

int main(void) {
    assert(mmap((void *)CTL_AT, 0x2000, PROT_READ | PROT_WRITE, MAP_FIXED | MAP_PRIVATE | MAP_ANONYMOUS, -1, 0) == (void *)CTL_AT);
    A[0] = (struct app){.slug = "player", .used = 1, .visible = 1, .live_pad = 1, .token = 101};
    A[1] = (struct app){.slug = "other", .used = 1, .visible = 1, .token = 201};
    buttons = PHONE_PAD_CROSS;
    tick();
    assert(packets == 1 && latest.active && !latest.held);
    foreground_pad_tick();
    assert(packets == 1);
    buttons = 0;
    tick();
    assert(latest.active && !latest.held);
    buttons = PHONE_PAD_RIGHT | PHONE_PAD_L1 | PHONE_PAD_CROSS;
    tick();
    assert(latest.active && latest.held == buttons && latest.h.token == 101);
    g_active = 1;
    int before = packets;
    const int samples_before = samples;
    tick();
    assert(packets == before + 1 && !latest.active && latest.h.token == 101);
    tick();
    assert(packets == before + 1 && samples == samples_before);
    A[1].live_pad = 1;
    tick();
    assert(packets == before + 2 && latest.active && !latest.held && latest.h.token == 201);
    unreadable = 1;
    tick();
    assert(!latest.active && !latest.held);
    g_held = 1;
    tick();
    assert(!latest.active && !latest.held);
    before = packets;
    tick();
    assert(packets == before);
    assert((uintptr_t)pad == 0xe463630);
    ctl.session = ctl.game = 12;
    assert(!update(pad, 0x800, 0x80000200, 0x101) && pad[12] == 0x80000b00);
    assert((uint16_t)ctl.sample == 0xb00);
    ctl.beat = __builtin_ia32_rdtsc() - 300000001;
    update(pad, 0x800, 0, 0);
    assert(pad[12] == 0x800);
    ctl.beat = __builtin_ia32_rdtsc();
    ctl.game++;
    update(pad, 0x800, 0, 0);
    assert(pad[12] == 0x800);
    ctl.game--;
    uint32_t other[16];
    uint64_t sample = ctl.sample;
    update(other, 0x800, 0, 0);
    assert(other[12] == 0x800 && sample == ctl.sample);
    ctl.beat = 0;
    unreadable = g_held = buttons = 0;
    g_focus = g_options = A[1].live_options = 1;
    A[1].heard = now;
    tick(); tick();
    assert(!ctl.beat);
    update(pad, 0x800, 0, 0);
    tick();
    assert(!ctl.beat && !latest.held);
    assert(update(pad, 0, 0, 0));
    tick();
    assert(ctl.beat);
    assert(!update(pad, 0x800, 0, 0) && !pad[12]);  // ZF from unfiltered OR
    tick();
    assert(latest.held == PHONE_PAD_OPTIONS);
    buttons = 0x4003;
    update(pad, 0x840, 0x80000200, 0x101);
    tick();
    assert(pad[12] == 0x80000340 && latest.held == 0x400b);
    buttons = 0;
    update(pad, 0, 0, 0);
    tick();
    before = packets;
    update(pad, 0x800, 0, 0);
    update(pad, 0, 0, 0);
    tick();
    assert(packets == before + 2 && prior.held == PHONE_PAD_OPTIONS && !latest.held);
    now += .13;
    tick();
    assert(!ctl.beat);
    update(pad, 0, 0, 0);
    tick();
    assert(ctl.beat);
    g_focus = 0;
    tick();
    assert(!ctl.beat);
    g_focus = 1;
    tick();
    update(pad, 0, 0, 0);
    tick();
    assert(ctl.beat);
    A[1].heard = now - .4;
    tick();
    assert(!ctl.beat);
    A[1].heard = now;
    tick();
    update(pad, 0, 0, 0);
    tick();
    assert(ctl.beat);
    A[1].token++;
    tick();
    assert(!ctl.beat);
    update(pad, 0, 0, 0);
    tick();
    assert(ctl.beat);
    A[1].visible = 0;
    tick();
    assert(!ctl.beat && !latest.active);
    puts("Foreground pad video-page gating, opening press, and handoff passed");
    return 0;
}
