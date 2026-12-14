// Run the real NC adapter against stock-shaped objects and drive phoned one poll at a time.
#include <assert.h>
#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <sys/types.h>
#include "copy_bounds.h"
#include "proto.h"
#pragma clang diagnostic ignored "-Wunused-function"

#define PDIR "tests/build/owntex"
#define OWNER PDIR "/owner"
#include <fcntl.h>
#include <netinet/in.h>
#include "files.h"
#include "pictures.h"
#include "screen.h"
#include "app.h"
#include "edit.c"
#define L(...) (printf(__VA_ARGS__), putchar('\n'))
#define ADDR(p) ((uint64_t)(uintptr_t)(p))
#define CTL ADDR(ctl)
#define BUF (CTL + 8)
#define READY CTL
#define SESSION (CTL + 0x7f4)
#define TOTAL 0x400
#define APPAREA 0x100000
#define OWNTEX_HEX ""
enum { H_PP = 4 };
static int fx_alive = 1, game_io, proc_reads, proc_writes;
static uint64_t fail_read;
static uint8_t ctl[0x1080] __attribute__((aligned(16))), arena[TOTAL + APPAREA] __attribute__((aligned(64)));
static uint8_t mgr[2][0x7e90], dict[8][64], texture[8][64], node[8][0x28];
static uint64_t g_abump, slots, members[8], dictionaries[8];
static uint32_t g_session = 33, g_hmask = 1u << H_PP, member_key[8], bucket;
static int g_pid = 42, g_phoneseen, g_build_known = 1, g_gdirty, g_icons, g_icon_tile, g_icon_edit;
static struct { uint64_t fn; } g_warm;
static double now;
static double phone_now(void) { return now; }
static int live(void) { return 1; }
static uint32_t session_new(void) { static unsigned n; return ++n; }
static int txp(uint64_t p) { return p != 0; }
static int hexb(const char *h, uint8_t *out, int n) { (void)h; (void)n; out[0] = 1; return 1; }
static int cp_alloc(const char *tag, int len, int near, uint64_t *fn) {
    assert(!strcmp(tag, "fb.icons.v1") && len == 1 && !near); *fn = 123; return 0;
}
static int cp_write(const char *tag, int off, uint8_t *buf, void *old, int n, uint64_t *fn) {
    assert(!strcmp(tag, "fb.icons.v1") && !off && buf[0] && !old && n == 1 && *fn == 123); return 0;
}
static char *fb_slurp(const char *path, size_t max, size_t *n) {
    FILE *f = fopen(path, "rb"); if (!f) return NULL;
    char *b = calloc(1, max + 1); size_t len = fread(b, 1, max, f); if (n) *n = len; fclose(f); return b;
}
static int fb_put(const char *path, const void *p, size_t n) {
    FILE *f = fopen(path, "wb"); assert(f && fwrite(p, 1, n, f) == n); return fclose(f);
}
// Symbols used by the ELF64 test build of owntex.asm.
uint8_t native_lock;
uint64_t manager, companion, heads, nodes;
uint32_t buckets = 1, capacity = 8;
static struct { uint64_t key; uint32_t value, next; } row[8];
#define PROC_A 0x9000
static int dr(uint64_t a, void *out, size_t n);
static int dw(uint64_t a, const void *data, size_t n);
// The kernel side of the game: owntex reaches it through kernel_get_proc (its identity) and the process copies only.
intptr_t kernel_get_proc(pid_t pid) { return fx_alive && pid == g_pid ? PROC_A : 0; }
int kernel_proc_copyout(pid_t pid, intptr_t addr, void *buf, size_t len) { (void)pid; proc_reads++; return dr((uint64_t)addr, buf, len); }
int kernel_proc_copyin(pid_t pid, const void *buf, intptr_t addr, size_t len) { (void)pid; proc_writes++; return dw((uint64_t)addr, buf, len); }
// The game's memory as the fixture models it (the host's own accesses are these too, ungated)
static int dr(uint64_t a, void *out, size_t n) {
    game_io++;
    if (fail_read && a == fail_read) { fail_read = 0; return -1; }
    switch (a) {
        case 0xc71ecc0: a = ADDR(&companion); break;
        case 0xc4710b0: a = ADDR(&manager); break;
        case 0xeb92428: a = ADDR(&nodes); break;
        case 0xeb92430: a = ADDR(&capacity); break;
        case 0xeb92438: a = ADDR(&heads); break;
        case 0xeb92440: a = ADDR(&buckets); break;
        case 0xeb923bc: assert(n == 4); *(uint32_t *)out = 4; return 0;
        case 0xeb923e8: a = ADDR(&slots); break;
        case 0xeb923f0: assert(n == 4); *(uint32_t *)out = 8; return 0;
    }
    // No reads of the manager or GPU texture by phoned.
    assert(a < ADDR(mgr) || a >= ADDR(mgr)+sizeof mgr);
    assert(a < ADDR(texture) || a >= ADDR(texture)+sizeof texture);
    memcpy(out, (void *)a, n); return 0;
}
static int write_count, fail_write;
static int dw(uint64_t a, const void *data, size_t n) {
    game_io++;
    if (++write_count == fail_write) return -1;
    memcpy((void *)a, data, n); return 0;
}
static int w32(uint64_t a, uint32_t v) { return dw(a, &v, 4); }
static int w64(uint64_t a, uint64_t v) { return dw(a, &v, 8); }
static uint32_t rdw(uint64_t a) { uint32_t v; dr(a, &v, 4); return v; }
static uint64_t rq(uint64_t a) { uint64_t v; dr(a, &v, 8); return v; }
static void advance(unsigned usec);
#define usleep advance
#include "registration.h"
static const char *held_slug; static int ft_holds(const char *slug, double t) { (void)t; return held_slug && !strcmp(slug, held_slug); }   // host.c: a toast shows its icon
#include "owntex.c"

static struct ot_entry lists[2][64], *list;
static int locks, calls, retires, abi_bad, freeze, snapshots;
void take(void *p) { assert(ADDR(p) == (locks ? manager + 0x7e70 : ADDR(&native_lock))); locks++; }
void drop(void *p) { assert(ADDR(p) == (locks == 2 ? manager + 0x7e70 : ADDR(&native_lock))); locks--; }
struct ctx { uint64_t *args, *ret; uint32_t argc, pad; uint64_t reserved[3]; };
void owntex_nc(struct ctx *);
void gallery(struct ctx *c) {
    assert(c->args[0] == 0 && c->args[1] == 1);
    c->ret[0] = 0xfc112024802f922dull; c->ret[1] = abi_bad ? 0 : 0x942ec71a;
}
uint64_t hash2(int type, const char *s) {
    assert(type == 2);
    for (int k = 0; k < PH_MAXAPPS; k++) if (!strcmp(s, ICONS[k].name)) return ICONS[k].key;
    abort();
}
void init(void *p, const char *s, int n) { assert(!s && !n); memset(p, 0, 16); }
void clear(void *p) { memset(p, 0, 16); }
void assign(char *p, const char *s) { assert(strlen(s)==14); strcpy(p,s); p[15] = (char)0x8e; }
int submit(void *m, int *index, const uint8_t *req) {
    assert(ADDR(m)==manager && locks==2 && *index==-1 && !access(OT_FILE,F_OK));
    struct ot_record *r = (void *)(ADDR(index)-40);
    uint8_t expected[64] = {0};
    w64(ADDR(expected), r->key); assign((char *)expected+8, r->name);
    w64(ADDR(expected)+0x18, ADDR(r+1)); w32(ADDR(expected)+0x20, OT_DDS);
    expected[0x24] = expected[0x28] = 1;
    assert(!memcmp(req, expected, 64));
    assert(fb_put(PDIR "/image.dds", r+1, OT_DDS)==0);
    int i = 0;
    while (i < 64 && list[i].state != 10) i++;
    assert(i < 64); calls++; *index = i;
    list[i] = (struct ot_entry){.index=i,.key=r->key,.state=2,.handle=OT_INVALID,.size=OT_DDS,.borrowed=1,.input=ADDR(r+1)};
    return 4;
}
static void tables(void) {
    bucket = UINT32_MAX; uint64_t prev = manager + 0x7dc0;
    for (int i = 0; i < 8; i++) if (row[i].key) {
        row[i].next = bucket; bucket = i; row[i].value = i;
        w64(prev, ADDR(node[i])); prev = ADDR(node[i])+0x20;
        w32(ADDR(node[i]), (4u<<22) + i);
    }
    w64(prev, manager+0x7dc8);
}
static void publish(int i) {
    struct ot_entry *e = list+i;
    e->state = 9; e->worker = 0; e->format = 0x62; e->kind = 2; e->mips = 1;
    e->width = e->height = 256; e->handle = (4u<<22) + i; e->texture = members[i] = ADDR(texture[i]);
    row[i].key = e->key;
    for (int k = 0; k < 8; k++) if (e->key == ICONS[k].key) member_key[i] = ICONS[k].member;
    uint64_t d = dictionaries[i] = ADDR(dict[i]);
    w64(d + 0x20, ADDR(member_key+i)); w32(d + 0x28, 1); w64(d + 0x30, ADDR(members+i));
    tables();
}
static void reset(int i) {
    list[i] = (struct ot_entry){.state=10, .index=UINT32_MAX, .handle=OT_INVALID};
}
static void rebuild(int which) {
    companion = 77 + which; manager = ADDR(mgr[which]); list = lists[which];
    w64(manager + 0x3b90, ADDR(list)); w32(manager + 0x3b8c, 64);
    w64(manager + 0x7e10, manager + 0x7df0);
    for (int i = 0; i < 64; i++) reset(i);
    memset(row, 0, sizeof row); tables();
}
static int posted(void) {
    uint32_t via = rdw(CTL + FB_NC_REQ);
    if (via != 1 && via != 4) return -1;
    return rdw(CTL + FB_NC_ARGS + 40);
}
static void pump(void) {
    int op = posted();
    assert(op >= 0 && rq(CTL + FB_NC_FN) == 123);
    struct ctx c = {.args=(uint64_t *)(CTL + FB_NC_ARGS), .ret=(uint64_t *)(CTL + FB_NC_RET), .argc=rdw(CTL + FB_NC_ARGC)};
    struct ot_record *r = (void *)c.args[2];
    w32(CTL + FB_NC_REQ, 2); owntex_nc(&c); w32(CTL + FB_NC_REQ, 3); assert(!locks);
    assert(!c.ret[0] && !c.ret[1]);   // leave the previous client reply alone
    if (op == OT_RETIRE && r->retired == 1) retires++;
    if (op == OT_SNAPSHOT) snapshots++;
}
static void advance(unsigned usec) {
    now += usec / 1e6;
    if (posted() >= 0) pump();
    if (freeze) return;
    for (int i = 0; i < 8; i++) {
        if (list[i].retire) { reset(i); row[i].key = 0; tables(); }
        else if (list[i].state == 2) publish(i);
    }
}
static void tick(void) { advance(100000); ot_tick(now); }
static void run(int n) { while (n--) tick(); }
static void until(int op) {
    for (int i = 0; i < 50 && posted() != op; i++) tick();
    assert(posted() == op);
}
static void add(int k) {
    A[k] = (struct app){.used=1,.ready=1,.fallback=0x1080+k,.id=0x1080+k,.npics=1};
    snprintf(A[k].slug, 24, "app%d", k);
    A[k].pic[0] = (struct pic){.icon=1,.done=1,.size=65536,.data=(uint8_t *)PIC1,.crc=crc32c(PIC1,sizeof PIC1)};
}
static void setup(int enabled) {
    unlink(OT_FILE);
    memcpy(ot_owner, "fixture", 8); fb_put(OWNER, ot_owner, strlen(ot_owner));
    memset(&ot,0,sizeof ot); ot_proc = 0; fx_alive = 1; g_icons = enabled;
    memset(A,0,sizeof A); memset(ctl,0,sizeof ctl); g_abump = TOTAL;
    calls = retires = abi_bad = freeze = snapshots = g_icon_tile = fail_write = 0; g_phoneseen = 1;
    g_build_known = 1; g_session++;
    slots = ADDR(dictionaries); nodes = ADDR(row); heads = ADDR(&bucket);
    w64(BUF, ADDR(arena)); w32(READY,1); w32(SESSION,g_session); w32(CTL+FB_NC_BEAT,55);
    rebuild(0); ot_attach(); add(0);
}
static void handover(int enabled) {
    ot_handoff(); memset(&ot,0,sizeof ot); ot_proc = 0; g_icon_tile = 0; g_icons = enabled;
    ot_attach(); assert(!ot.blocked);
}
static void screen(int enabled, const char *file) {
    setup(enabled);
    struct app *a = A;
    a->pic[0].legacy = 12; a->npages = 1; a->ssize = a->psz[0] = sizeof APP_SCREEN;
    a->screen = malloc(a->ssize); memcpy(a->screen, APP_SCREEN, a->ssize);
    icon_screen(a, 0); assert(!fb_put(file, a->screen, a->ssize)); free(a->screen);
}
int main(void) {
    struct ph_reg reg = {.glyph=12,.npics=1,.pad={2},.pic_w={256},.pic_h={256},.pic_fmt={0x62},.pic_size={65536}};
    g_icons=1; assert(icon_registration(&reg)==0 && reg.glyph==12);
    reg.flags=PH_REG_ICON; g_icons=0; assert(icon_registration(&reg)==1 && reg.glyph==12);
    g_icons=1; assert(icon_registration(&reg)==1 && reg.glyph==2);
    reg.pic_size[0]--; assert(icon_registration(&reg)<0);
    reg.pic_size[0]++; reg.flags|=PH_REG_LIVE_PAGE; assert(icon_registration(&reg)<0);
    screen(1, PDIR "/owned"); screen(0, PDIR "/legacy");
    setup(0); run(5); assert(!ot_proc && !calls && g_abump == TOTAL && access(OT_FILE,F_OK));
    setup(1); A[0].fallback = 0; run(10); assert(!calls && g_abump == TOTAL); // old client
    setup(1); g_phoneseen = 0; run(20); assert(!calls && !snapshots && g_abump == TOTAL);   // nothing before the phone opens in play
    setup(1); for (int k = 1; k < 8; k++) add(k);
    until(OT_SUBMIT); assert(rdw(CTL+FB_NC_REQ)==1 && A[0].id == A[0].fallback);
    run(25); assert(calls==8 && ot_count()==8 && !ot.blocked);
    for (int k = 0; k < 8; k++) assert(ot.ready[k] && A[k].id == A[k].fallback && list[k].input == ot_slot(k)+128);
    ot_tile_loaded(1); run(3);
    assert(g_gdirty && proc_reads && proc_writes);
    for (int k = 0; k < 8; k++) assert(A[k].id == ICON_BASE+k);
    uint64_t bump = g_abump;
    handover(1); run(12); assert(calls==8 && !retires && ot_count()==8 && g_icon_tile && g_abump==bump);
    { uint64_t k3; uint32_t m3; held_slug = A[3].slug;   // a toast shows app 3's icon: it stays (ready) after the app is gone, until the toast is
      A[3].used = 0; run(9); assert(!retires && ot.ready[3] && ot_icon(A[3].slug, &k3, &m3) && k3 == ICONS[3].key);
      held_slug = NULL; }
    run(9); assert(retires==1 && !ot.r[3].serial && ot_count()==7);
    add(3); run(9); assert(calls==9 && A[3].id==ICON_BASE+3 && g_abump==bump);
    // Phone model changes alone don't throw away the gallery. Full teardown does.
    ot_recheck(); run(8); assert(calls==9 && A[0].id==ICON_BASE);
    companion = 0; manager = 1; run(4); assert(A[0].id == A[0].fallback);
    rebuild(1); run(30); assert(calls==17 && retires==1 && ot_count()==8 && A[7].id==ICON_BASE+7);
    ot_stop(); assert(!ot_count() && retires==9 && bucket==UINT32_MAX);
    for (int i=0; i<64; i++) assert(list[i].state==10);
    // A new manager arrives before the adapter runs. Even a still-set stale global must not be followed.
    setup(1); until(OT_SUBMIT); companion=0; pump(); assert(!calls); rebuild(1); run(10); assert(calls==1 && ot.ready[0]);
    // Same heap addresses after a rebuild. An observed teardown and a clean
    // slot, store and tracking list are all required before the input changes.
    setup(1); run(10); ot_tile_loaded(1); run(2); assert(A[0].id==ICON_BASE);
    rebuild(0); now+=6; run(6); assert(calls==1 && ot_count() && !ot.ready[0]);
    companion=0; run(3); rebuild(0); run(12); assert(calls==2 && !retires && ot.ready[0]);
    // A screen re-registration may precede the last picture by several polls.
    A[0].pic[0].done=0; run(8); assert(!retires && calls==2);
    A[0].pic[0].done=1; run(8); assert(!retires && calls==2 && ot.ready[0]);
    A[0].pic[0].crc++; run(12); assert(retires==1 && calls==3 && ot.ready[0]);
    // Simulate a predecessor leaving between recording the intent and publishing it.
    setup(1); until(OT_SUBMIT); w32(CTL+FB_NC_REQ,0); handover(1); run(12);
    assert(calls==1 && ot.ready[0] && !retires);
    // A host change after posting must neither submit twice nor lose the first request.
    setup(1); until(OT_SUBMIT); handover(1); run(10); assert(calls==1 && ot.ready[0] && !retires);
    A[0].used=0; handover(1); run(15); assert(calls==1 && !retires && ot_count());
    add(0); run(6); assert(calls==1 && !retires && ot.ready[0]);
    handover(0); run(12); assert(calls==1 && retires==1 && !ot_count());
    setup(1); run(10); A[0].used=0; until(OT_RETIRE); handover(1); run(10);
    assert(calls==1 && retires==1 && !ot_count());
    setup(1); run(10); A[0].used=0; handover(1);
    now+=9; run(10); assert(!ot_count() && retires==1);
    // A visible widget still owns a reference. Don't reuse the input until the tracking node and key are gone too.
    setup(1); run(10); freeze=1; A[0].used=0; until(OT_RETIRE); pump();
    assert(list[0].retire); reset(0); add(0); A[0].pic[0].crc++; run(8);
    assert(calls==1 && ot.r[0].serial && !ot.ready[0]); handover(1); run(4);
    assert(calls==1 && retires==1); row[0].key=0; tables(); freeze=0; run(10);
    assert(calls==2 && retires==1 && ot.ready[0]);
    // Collision after the snapshot, checked once more under lock.
    setup(1); until(OT_SUBMIT); row[0].key=ICONS[0].key; tables(); run(6); assert(!calls);
    setup(1); until(OT_SUBMIT); list[63].key=ICONS[0].key; run(6); assert(!calls);
    setup(1); until(OT_SUBMIT); abi_bad=1; run(6); assert(!calls);
    // Don't interrupt the worker. The first published handle can race state 8.
    setup(1); freeze=1; until(OT_SUBMIT); pump(); A[0].used=0; list[0].state=5; list[0].worker=1; run(5);
    assert(!retires && !list[0].retire); list[0].state=8; list[0].worker=0; until(OT_RETIRE);
    publish(0); pump(); assert(!list[0].retire); freeze=0; run(12);
    assert(!ot_count() && calls==1 && retires==1);
    setup(1); run(10); A[0].used=0; until(OT_RETIRE); list[0].key++; pump(); run(5);
    assert(!list[0].retire && ot.blocked && !retires);
    setup(1); g_phoneseen=0; w32(CTL+FB_NC_SID,11); run(5); assert(!calls); g_phoneseen=1; until(OT_SUBMIT);
    assert(rdw(CTL+FB_NC_REQ)==1 && rdw(CTL+FB_NC_SID)==11);
    // An app's pinned script that the always-on hook still sees: the snapshot rides that hook, the pin stays.
    setup(1); w32(CTL+FB_NC_SID,11); w32(CTL+FB_NC_SEEN+4*(11&7),11); assert(ot_channel(OT_SNAPSHOT)==4);
    until(OT_SUBMIT); assert(rdw(CTL+FB_NC_SID)==11);
    w32(CTL+FB_NC_SEEN+4*(11&7),19); assert(ot_channel(OT_SNAPSHOT)!=4);
    // A missed process listing can't erase the locator for a still-running game.
    setup(1); run(10); ot_game_gone(); assert(!access(OT_FILE,F_OK));
    g_build_known=1; ot_attach(); run(6); assert(ot.ready[0] && calls==1 && !retires);
    // Stopping while a widget holds the dictionary keeps a recoverable receipt.
    setup(1); run(10); freeze=1; ot_stop(); assert(retires==1 && ot_count() && !access(OT_FILE,F_OK));
    freeze=0; handover(0); run(10); assert(!ot_count() && retires==1);
    // A failed write must not publish any input.
    setup(1); fail_write=write_count+1; run(8); assert(!calls && ot.blocked);
    setup(1); run(10); fx_alive=0; int io=game_io; now+=1; ot_tick(now); ot_game_gone();
    assert(game_io==io && !ot_proc && !ot_count() && access(OT_FILE,F_OK));
    unlink(OWNER); puts("Gallery adapter, eight icons, manager replacement, retirement and handover passed");
}
