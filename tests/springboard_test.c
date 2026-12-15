// Host-only test of the hook springboards (sdk/runtime/sb.asm) and the host's update protocol (host.c hooks_drain /
// hook_write / hooks_on). It maps the springboards, the hooks' code areas, the control block and stand-in hook sites at
// their real addresses, installs the springboards as phoned does, then has game-like threads call the sites while a
// host thread replaces a hook's code over and over. Two bodies of different instruction lengths: a thread running torn
// code crashes or miscounts. Mode "unsafe" swaps without the protocol, "nosettle" turns the hook on again right after
// the rewrite (both controls: they should fail).
// usage: springboard_test <sb.bin> <bodyA.bin> <bodyB.bin> <sb2.bin> <pp.bin> <seconds> [unsafe|nosettle]
#define _GNU_SOURCE
#include <asm/prctl.h>
#include <assert.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>
#include "../sdk/runtime/proto.h"

#define SPRING 0x805ae000ull
#define CTL    0x8073e000ull   // ctl.inc CTL_VA
#define SBIN   (CTL + 0xee0)
#define SBEN   (CTL + 0xef0)
#define CNT    (CTL + 0x100)   // bodies: 4 x u32 per-hook run counts (+0x10: body B's notify count)
static const struct { uint64_t site, body; int nops; uint8_t orig[8]; } H[] = {
    { 0x71604f0, 0x805ae200, 1, {0x55, 0x48, 0x89, 0xe5, 0x41, 0x57, 0x41, 0x56} },
    { 0x209de30, 0x805af100, 1, {0x55, 0x48, 0x89, 0xe5, 0x41, 0x57, 0x41, 0x56} },
    { 0x33ae110, 0x805af500, 1, {0x55, 0x48, 0x89, 0xe5, 0x41, 0x57, 0x41, 0x56} },
    { 0x25ca33c, 0x805af600, 2, {0xc6, 0x85, 0x5b, 0xfd, 0xff, 0xff, 0x01, 0xc7} },
    { 0x6f5d2e0, 0x805af700, 1, {0x55, 0x48, 0x89, 0xe5, 0x41, 0x57, 0x41, 0x56} } };
static void *map(uint64_t a, size_t n) {
    void *p = mmap((void *)(a & ~0xfffull), n, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    if (p == MAP_FAILED) { perror("mmap"); exit(2); } return p; }
static uint8_t *slurp(const char *f, size_t *n) {
    FILE *fp = fopen(f, "rb"); if (!fp) { perror(f); exit(2); } static uint8_t b[5][4096]; static int k; uint8_t *o = b[k++];
    *n = fread(o, 1, 4096, fp); fclose(fp); return o; }
#define U32(a) ((_Atomic uint32_t *)(uintptr_t)(a))
static void jmp_at(uint8_t j[8], const uint8_t orig[8], uint64_t site, uint64_t to, int nops) {
    memcpy(j, orig, 8); int32_t r = (int32_t)(to - (site + 5)); j[0] = 0xe9; memcpy(j + 1, &r, 4); memset(j + 5, 0x90, nops); }

// stand-in sites: prologue sites return 7 through the displaced prologue; the walker site returns the byte the
// springboard tail's displaced mov stored (1) plus the next instruction's (mov dword [rbp-0x2b0], 5)
static void site_fn(int h) {
    uint8_t *p = (uint8_t *)(uintptr_t)H[h].site;
    if (h < 3) { static const uint8_t f[] = {0x55, 0x48, 0x89, 0xe5, 0x41, 0x57, 0x41, 0x56, 0xb8, 7, 0, 0, 0, 0x41, 0x5e, 0x41, 0x5f, 0x5d, 0xc3};
        memcpy(p, f, sizeof f); return; }
    // the walker site is mid-function: its prologue goes before it
    static const uint8_t pre[] = {0x55, 0x48, 0x89, 0xe5, 0x48, 0x81, 0xec, 0x00, 0x03, 0x00, 0x00, 0xc6, 0x85, 0x5b, 0xfd, 0xff, 0xff, 0x00};   // byte = 0
    static const uint8_t at[] = {0xc6, 0x85, 0x5b, 0xfd, 0xff, 0xff, 0x01, 0xc7, 0x85, 0x50, 0xfd, 0xff, 0xff, 5, 0, 0, 0,
        0x0f, 0xb6, 0x85, 0x5b, 0xfd, 0xff, 0xff, 0x03, 0x85, 0x50, 0xfd, 0xff, 0xff, 0xc9, 0xc3};   // movzx eax, byte; add eax, dword; leave; ret
    memcpy(p - sizeof pre, pre, sizeof pre); memcpy(p, at, sizeof at); }
static int call_site(int h) { uint64_t a = H[h].site - (h == 3 ? 18 : 0); return ((int (*)(void))(uintptr_t)a)(); }

// Real PP body and SB2. Stand in for the game's TLS with GS (Linux owns FS), and
// return the handler's incoming ctx so a lost rdi or a wrong tail fails the test.
static void *(*coords)(void *);
struct ctx { uint64_t *args, *ret; uint32_t argc, pad; uint64_t scratch[3]; };
static void native(struct ctx *c) {
    assert(*U32(CTL + FB_NC_REQ) == 2 && c->argc == 1 && c->args[0] == 42);
    assert(!c->pad && !c->scratch[0] && !c->scratch[1] && !c->scratch[2]);
    assert(coords(c) == c);   // a nested call must pass through
    c->ret[0] = 77;
}
static void test_pp(const char *sbfile, const char *ppfile) {
    size_t sn, pn; uint8_t *sb = slurp(sbfile, &sn), *pp = slurp(ppfile, &pn);
    assert(sn == 0x40 && pn <= 0x1c0 && !memcmp(pp+6, "\x64\x4c\x8b\x1c\x25\0\0\0\0", 9));
    int32_t back; memcpy(&back, sb+0x26, 4);
    assert(sb[0x25] == 0xe9 && SPRING+0x12a+back == H[4].site+6);
    pp[6] = 0x65;
    uintptr_t tls[64] = {0}, thread[2] = {0}, saved;
    uint32_t script[0x350/4 + 1] = {0};
    tls[0] = (uintptr_t)thread; tls[0x180/8] = (uintptr_t)&tls[0x180/8];
    thread[1] = (uintptr_t)script; script[0x350/4] = 19;
    assert(!syscall(SYS_arch_prctl, ARCH_GET_GS, &saved));
    assert(!syscall(SYS_arch_prctl, ARCH_SET_GS, tls[0x180/8]));
    memcpy((void *)H[4].body, pp, pn); memcpy((void *)(SPRING+0x100), sb, sn);
    map(H[4].site, 0x1000);
    uint8_t *p = (void *)H[4].site;
    jmp_at(p, H[4].orig, H[4].site, SPRING+0x100, H[4].nops);
    memcpy(p+8, "\x48\x89\xf8\x41\x5e\x41\x5f\x5d\xc3", 9);   // mov rax,rdi; pop r14,r15,rbp; ret
    coords = (void *)p;
    assert(coords(script) == script && !*U32(CTL + FB_NC_BEAT));
    *U32(CTL+0xe9c) = 1;
    *U32(CTL + FB_NC_ARGC) = 1; *U32(CTL + FB_NC_ARGS) = 42;
    *(uintptr_t *)(CTL + FB_NC_FN) = (uintptr_t)native;
    *U32(CTL + FB_NC_SID) = 20; *U32(CTL + FB_NC_REQ) = 4;
    assert(coords(script) == script && *U32(CTL + FB_NC_REQ) == 4 && *U32(CTL + FB_NC_SEEN + 3*4) == 19);
    *U32(CTL + FB_NC_SID) = 19;
    assert(coords(script) == script && *U32(CTL + FB_NC_REQ) == 3 && *U32(CTL + FB_NC_RET) == 77);
    assert(*U32(CTL + FB_NC_BEAT) == 3 && *U32(CTL + FB_NC_WHO) == 19 && *U32(CTL + FB_NC_VIA) == 2);
    assert(*U32(CTL+0xed8) == 1 && !*U32(CTL+0xe98));
    assert(!syscall(SYS_arch_prctl, ARCH_SET_GS, saved));
    puts("GET_ENTITY_COORDS: original context, script filter, nested call and NCREQ 4 passed");
}

static atomic_int stop; static int unsafe, nosettle;
static atomic_ulong calls, bad;
static void *worker(void *x) {
    (void)x; while (!atomic_load(&stop)) { int r = call_site(0); atomic_fetch_add(&calls, 1); if (r != 7) atomic_fetch_add(&bad, 1); }
    return NULL; }
// the host's protocol (host.c): off, wait for no thread inside, rewrite, on
static int drain(int h) {
    atomic_store(U32(SBEN + 4 * h), 0);
    for (int i = 0; i < 500000; i++) { if (!atomic_load(U32(SBIN + 4 * h))) return 1; sched_yield(); }
    return 0; }

int main(int argc, char **argv) {
    if (argc < 7) { fprintf(stderr, "usage: %s sb.bin bodyA.bin bodyB.bin sb2.bin pp.bin seconds [unsafe|nosettle]\n", argv[0]); return 2; }
    unsafe = argc > 7 && !strcmp(argv[7], "unsafe"); nosettle = argc > 7 && !strcmp(argv[7], "nosettle");
    size_t sn, an, bn; uint8_t *sb = slurp(argv[1], &sn), *ba = slurp(argv[2], &an), *bb = slurp(argv[3], &bn);
    if (sn != 0x100) { fprintf(stderr, "springboards: %zu bytes\n", sn); return 2; }
    map(0x805ae000, 0x2000); map(CTL, 0x2000);
    test_pp(argv[4], argv[5]);
    for (int h = 0; h < 4; h++) map(H[h].site, 0x2000);
    // the other hooks' code: count and go to the tail (jmp rel32 to SPRING + 0x40 h + 0x18)
    // (lock inc dword [rip+rel32]: CTL is above 2 GB, reached RIP-relative like the caves do, ctl.inc)
    for (int h = 1; h < 4; h++) { uint8_t *c = (uint8_t *)(uintptr_t)H[h].body; int32_t d = (int32_t)(CNT + 4 * h - (H[h].body + 7));
        uint8_t inc[7] = {0xf0, 0xff, 0x05}; memcpy(inc + 3, &d, 4); memcpy(c, inc, 7);
        int32_t r = (int32_t)(SPRING + 0x40 * h + 0x18 - (H[h].body + 12)); c[7] = 0xe9; memcpy(c + 8, &r, 4); }
    memcpy((void *)(uintptr_t)H[0].body, ba, an);
    // install as phoned does: code, springboards, sites, then on
    memcpy((void *)(uintptr_t)SPRING, sb, sn);
    for (int h = 0; h < 4; h++) { site_fn(h); uint8_t j[8]; jmp_at(j, H[h].orig, H[h].site, SPRING + 0x40ull * h, H[h].nops); memcpy((void *)(uintptr_t)H[h].site, j, 8); }
    // every hook off: each site still runs the game's own code (through the tail)
    int ok = 1;
    for (int h = 0; h < 4; h++) { int r = call_site(h); if (r != (h == 3 ? 6 : 7)) { printf("hook %d off: site returned %d\n", h, r); ok = 0; } }
    for (int h = 0; h < 4; h++) atomic_store(U32(SBEN + 4 * h), 1);
    for (int h = 0; h < 4; h++) { int r = call_site(h); if (r != (h == 3 ? 6 : 7)) { printf("hook %d on: site returned %d\n", h, r); ok = 0; } }
    for (int h = 1; h < 4; h++) if (atomic_load(U32(CNT + 4 * h)) != 1) { printf("hook %d: its code ran %u times (1 expected)\n", h, atomic_load(U32(CNT + 4 * h))); ok = 0; }
    if (atomic_load(U32(CNT)) != 1) { printf("notify: its code ran %u times\n", atomic_load(U32(CNT))); ok = 0; }
    for (int h = 0; h < 4; h++) if (atomic_load(U32(SBIN + 4 * h))) { printf("hook %d: %u threads counted inside after the calls\n", h, atomic_load(U32(SBIN + 4 * h))); ok = 0; }
    printf("springboards: every site runs its own code with the hook off and on, the code ran once each: %s\n", ok ? "ok" : "FAILED");
    if (!ok) return 1;

    // stress: workers through the notify site while the host replaces its code A <-> B
    int nw = (int)sysconf(_SC_NPROCESSORS_ONLN) - 2; if (nw < 2) nw = 2; if (nw > 16) nw = 16;
    pthread_t t[16]; for (int i = 0; i < nw; i++) pthread_create(&t[i], NULL, worker, NULL);
    double secs = atof(argv[6]); struct timespec t0, now; clock_gettime(CLOCK_MONOTONIC, &t0);
    unsigned long swaps = 0, timeouts = 0; uint8_t *body = (uint8_t *)(uintptr_t)H[0].body;
    for (;;) {
        clock_gettime(CLOCK_MONOTONIC, &now); if (now.tv_sec - t0.tv_sec + (now.tv_nsec - t0.tv_nsec) / 1e9 > secs) break;
        const uint8_t *src = swaps & 1 ? ba : bb; size_t n = swaps & 1 ? an : bn;
        if (unsafe) { for (size_t i = 0; i < n; i++) ((volatile uint8_t *)body)[i] = src[i]; }   // live rewrite, byte by byte
        else { if (!drain(0)) { timeouts++; atomic_store(U32(SBEN), 1); continue; }
               for (size_t i = 0; i < n; i++) ((volatile uint8_t *)body)[i] = src[i];
               if (!nosettle) usleep(1000);   // (host.c: SETTLE) a thread may have fetched the old bytes ahead of its count in:
               atomic_store(U32(SBEN), 1); }  // it reads SBEN 0 and takes the tail only if SBEN stays 0 that long
        swaps++; usleep(rand() % 200);
    }
    atomic_store(&stop, 1); for (int i = 0; i < nw; i++) pthread_join(t[i], NULL);
    uint32_t a = atomic_load(U32(CNT)), b = atomic_load(U32(CNT + 0x10)), in = atomic_load(U32(SBIN));
    printf("stress: %d threads, %lu site calls, %lu code swaps (%lu drain timeouts), code A ran %u, B %u, wrong results %lu, counted inside at the end %u\n",
           nw, atomic_load(&calls), swaps, timeouts, a, b, atomic_load(&bad), in);
    int pass = !atomic_load(&bad) && !in && swaps > 100 && a > 1000 && b > 1000;
    printf("%s\n", pass ? "springboard swap test passed" : "springboard swap test FAILED");
    return !pass;
}
