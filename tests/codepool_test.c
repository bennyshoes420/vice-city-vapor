/* codepool_test.c - phoned's code and data space (host.c cp_* / dp_*) on a made-up game: module, CTL, heap.
 * tests/codepool_test.py puts host.c's functions in at @BODY@ and runs it. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include "proto.h"
#define PDIR "tests/build"
#define L(...) (printf(__VA_ARGS__), putchar('\n'))
#define CTL 0x8073e000ull   /* ctl.inc CTL_VA */
#define HEAP 0x20000000ull
static pid_t g_pid = 5; static uint64_t g_cr3 = 1;
static double g_now = 1000; static double phone_now(void) { return g_now; }
static uint8_t mem[0x805b0000 - 0x805ac000], ctl[0x1000], heap[0x10000], modhead[0x40], ro[0x100];   /* ro: 0xA5BDF80.. (a vtable) */
static int allz(const uint8_t *b, size_t n) { for (size_t i = 0; i < n; i++) if (b[i]) return 0; return 1; }
static int g_nc_ok = 1, g_ncalls;
static uint8_t *M(uint64_t a) {
    if (a >= 0x805ac000 && a < 0x805b0000) return mem + (a - 0x805ac000);
    if (a >= CTL && a < CTL + 0x1000) return ctl + (a - CTL);
    if (a >= 0x801a0000 && a < 0x801a0040) return modhead + (a - 0x801a0000);
    if (a >= HEAP && a < HEAP + 0x10000) return heap + (a - HEAP);
    if (a >= 0xA5BDF80 && a < 0xA5BE080) return ro + (a - 0xA5BDF80);
    printf("bad address %#llx\n", (unsigned long long)a); exit(1);
}
static int dr(uint64_t a, void *b, size_t n) { if (a == CTL + 0xe74 && g_nc_ok) (*(uint32_t *)M(a))++; memcpy(b, M(a), n); return 0; }
static int prw(uint64_t a, void *b, size_t n, int w) { if (w) memcpy(M(a), b, n); else memcpy(b, M(a), n); return 0; }
static int dw(uint64_t a, const void *b, size_t n) {
    memcpy(M(a), b, n);
    if (a == CTL + 0xe40 && *(const uint32_t *)b == 4 && g_nc_ok) {   /* the always-on hook: runs NCFN (the thunk) */
        uint64_t fn; memcpy(&fn, M(CTL + 0xe48), 8);
        static const uint8_t th0[] = {0x53, 0x48,0x8b,0x5f,0x08};
        if (memcmp(M(fn), th0, 5) || *(uint64_t *)M(CTL + 0x650) != 0x10000) { puts("FAIL: the call isn't the thunk with the size"); exit(1); }
        memset(heap, 0xab, sizeof heap); uint64_t r = HEAP; memcpy(M(CTL + 0xe50), &r, 8); *(uint32_t *)M(CTL + 0xe40) = 3; g_ncalls++;
    }
    return 0;
}
static uint32_t rdw(uint64_t a) { uint32_t v = 0; dr(a, &v, 4); return v; }
static uint64_t rq(uint64_t a) { uint64_t v = 0; dr(a, &v, 8); return v; }
static int w32(uint64_t a, uint32_t v) { return dw(a, &v, 4); }
static int w64(uint64_t a, uint64_t v) { return dw(a, &v, 8); }
enum { H_PP = 4 }; static unsigned g_hmask = 1u << H_PP; static int g_nt = 1, g_sock = -1;   /* the native-call queue's */
static int live(void) { return 1; }   /* the game in play (host.c live()): apps' calls may run */
#define NC_SETTLE_S 0
static char *fb_slurp(const char *p, size_t mx, size_t *n) { FILE *f = fopen(p, "r"); if (!f) return 0; char *b = calloc(1, mx + 1); fread(b, 1, mx, f); fclose(f); return b; }
/*@BODY@*/
static int dp_get(const char *tag, uint32_t len, uint64_t *out) {   /* dp_alloc as a payload sees it: asked until answered */
    int r;
    for (int i = 0; i < 200 && (r = dp_alloc(tag, len, out)) == PH_CODE_PENDING; i++) { nq_tick(g_now); g_now += 0.05; }
    return r;
}

#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); return 1; } } while (0)
int main(void) {
    remove("tests/build/code"); g_ncon = 1;
    static const uint8_t sig[16] = {0x48,0x83,0x3d,0xc2,0xe0,0x18,0x00,0x00,0x75,0xac,0xeb,0xb6,0x31,0xdb,0xeb,0xe7};
    uint64_t a = 0, b = 0, c = 0, d = 0;
    CHECK(cp_module() == -1 && cp_alloc("early", 64, 0, &d) == PH_CODE_NOPOOL);   /* not loaded yet: asked again, not latched */
    static const uint8_t pro[4] = {0x55, 0x48, 0x89, 0xe5}; memcpy(M(0x801a0010), pro, 4); CHECK(cp_module() == -1);   /* its tail not in yet */
    memcpy(M(CP_END - 16), sig, 16); CHECK(cp_module() == 1);
    CHECK(cp_alloc("ps.spawn", 238, 0, &a) == 0 && a == CP_LO);
    CHECK(M(a)[0] == 0x0f && M(a)[1] == 0x0b && M(a)[237] == 0x0b && M(a)[238] == 0);
    CHECK(cp_alloc("ps.guard", 120, 0x6974FB7, &b) == 0 && b >= a + 238 + 64 && b % 64 == 0);
    CHECK(cp_alloc("ps.spawn", 200, 0, &c) == 0 && c == a);          /* same tag: same block */
    memset(M(b + 0x200), 0x90, 10);                                    /* someone else's bytes: skipped */
    CHECK(cp_alloc("fm.foot", 160, 0, &c) == 0 && (c >= b + 0x200 + 10 || c + 160 + 64 <= b + 0x200));
    CHECK(cp_alloc("far", 64, 0x500000, &d) == PH_CODE_FAR);           /* eboot start: out of rel32 reach */
    CHECK(cp_alloc("bad tag", 64, 0, &d) == PH_CODE_BAD && cp_alloc("x", 0, 0, &d) == PH_CODE_BAD);
    /* data: one heap block from the game, then by tag */
    uint64_t x = 0, y = 0, z = 0;
    CHECK(dp_get("ps.desc", 0x170, &x) == 0 && x == HEAP && g_ncalls == 1 && M(x)[0] == 0 && M(x)[0x16f] == 0 && M(x)[0x170] == 0xab);
    CHECK(dp_get("ps.refs", 0x20, &y) == 0 && y == HEAP + 0x170 && g_ncalls == 1);
    CHECK(dp_get("ps.desc", 0x100, &z) == 0 && z == x);
    CHECK(*(uint32_t *)M(CTL + 0xe40) == 0);                           /* the NC block is free again */
    CHECK(dp_get("big", 0x10000, &z) == PH_CODE_FULL);
    CHECK(cp_alloc("huge", 0x1000, 0, &d) == 0 && d + 0x1000 <= 0x805ae000);
    CHECK(cp_alloc("huge2", 0x1000, 0, &d) == PH_CODE_FULL);   /* phoned's own 8 KB at the top: never handed out */
    /* writes: phoned writes an app's bytes into its block */
    static const uint8_t img1[8] = {0x48,0x31,0xc0,0xc3,0x90,0x90,0x90,0x90}, img2[8] = {0xb8,1,0,0,0,0xc3,0x90,0x90};
    CHECK(cp_write("ps.spawn", 0, img1, NULL, 8, &d) == 0 && d == a && !memcmp(M(a), img1, 8) && M(a)[8] == 0x0f);
    CHECK(cp_write("ps.spawn", 0, img2, NULL, 8, &d) == 0 && !memcmp(M(a), img2, 8));      /* over its own last write */
    CHECK(cp_write("ps.spawn", 0, img2, NULL, 8, &d) == 0);                                /* the same bytes again */
    CHECK(cp_write("ps.spawn", 9, img1, NULL, 8, &d) == 0 && !memcmp(M(a + 9), img1, 8));   /* odd offset: filler 0b 0f .. */
    CHECK(cp_write("ps.spawn", 234, img1, NULL, 8, &d) == PH_CODE_NOBLOCK);                /* past the block's end */
    CHECK(cp_write("nope", 0, img1, NULL, 8, &d) == PH_CODE_NOBLOCK);
    M(b)[3] = 0xe9;                                                                       /* someone else's byte in ps.guard */
    CHECK(cp_write("ps.guard", 0, img1, NULL, 8, &d) == PH_CODE_BUSY && M(b)[0] == 0x0f);  /* refused: nothing written */
    uint8_t seen[8]; memcpy(seen, M(b), 8);
    CHECK(cp_write("ps.guard", 0, img1, seen, 8, &d) == 0 && !memcmp(M(b), img1, 8));      /* with the old bytes: taken */
    /* read-only data: compare and write, one owner per range, the original back ends it */
    remove("tests/build/rodata");
    uint64_t vt = 0xA5BDFE0 + 0x10, orig = 0x1234567, mine = 0x805ac0c0, other = 0x805ac100, v;
    memcpy(M(vt), &orig, 8);
    CHECK(ro_write("ps.save", vt, (uint8_t *)&mine, (uint8_t *)&other, 8) == PH_CODE_BUSY && !memcmp(M(vt), &orig, 8));   /* old isn't there */
    CHECK(ro_write("ps.save", vt, (uint8_t *)&mine, (uint8_t *)&orig, 8) == 0 && !memcmp(M(vt), &mine, 8) && g_ron == 1);
    CHECK(ro_write("ps.save", vt, (uint8_t *)&mine, (uint8_t *)&orig, 8) == 0 && g_ron == 1);                         /* again: done */
    CHECK(ro_write("other", vt, (uint8_t *)&other, (uint8_t *)&mine, 8) == PH_CODE_BUSY && !memcmp(M(vt), &mine, 8));   /* someone else's patch */
    CHECK(ro_write("other", vt + 4, (uint8_t *)&other, (uint8_t *)&mine, 4) == PH_CODE_BUSY);                           /* overlapping it */
    CHECK(ro_write("ps.save", 0x93692e0, (uint8_t *)&mine, (uint8_t *)&orig, 8) == PH_CODE_RANGE);                      /* code: never */
    CHECK(ro_write("ps.save", 0xa2c8ec0 - 4, (uint8_t *)&mine, (uint8_t *)&orig, 8) == PH_CODE_RANGE);                  /* runs past .rodata */
    CHECK(ro_write("ps.save", 0xEBC6000, (uint8_t *)&mine, (uint8_t *)&orig, 8) == PH_CODE_RANGE);                      /* writable data: the app's own */
    g_ropid = -1;                                                                                                      /* a phoned taking over: the file */
    CHECK(ro_write("other", vt, (uint8_t *)&other, (uint8_t *)&mine, 8) == PH_CODE_BUSY && g_ron == 1);
    CHECK(ro_write("ps.save", vt, (uint8_t *)&orig, (uint8_t *)&mine, 8) == 0 && !memcmp(M(vt), &orig, 8) && g_ron == 0);   /* put back: ended */
    CHECK(ro_write("other", vt, (uint8_t *)&other, (uint8_t *)&orig, 8) == 0 && (memcpy(&v, M(vt), 8), v == other));     /* free again */
    int n = g_cpn; g_cppid = -1; g_dppid = -1;                         /* a phoned taking over: the ledger file */
    CHECK(cp_write("ps.spawn", 0, img1, NULL, 8, &d) == PH_CODE_BUSY);                     /* its last write isn't known to the new one */
    CHECK(cp_write("ps.spawn", 0, img1, img2, 8, &d) == 0 && !memcmp(M(a), img1, 8));      /* ... unless the app gives it */
    CHECK(cp_alloc("ps.guard", 120, 0, &d) == 0 && d == b && g_cpn == n);
    CHECK(cp_alloc("takeover", 64, 0, &d) == 0 && g_cpn == n + 1);       /* saves before the data ledger is loaded */
    g_cppid = g_dppid = -1; g_cpn = g_dpn = 0; g_dpbase = 0;            /* another takeover: read back what was saved */
    CHECK(dp_get("ps.refs", 0x20, &z) == 0 && z == y && g_ncalls == 1);
    CHECK(cp_alloc("takeover", 64, 0, &c) == 0 && c == d && g_cpn == n + 1);
    CHECK(dp_get("ps.flags", 0x18, &z) == 0 && z == HEAP + 0x190);
    g_pid = 6; g_nc_ok = 0; nq_game_gone(); g_ncon = 1;               /* a new game, its hook not running yet */
    CHECK(cp_write("ps.guard", 0, img1, NULL, 8, &d) == PH_CODE_NOBLOCK);                  /* the old game's block: not this game's */
    CHECK(cp_alloc("ps.guard", 120, 0, &d) == 0 && g_cpn == 1);
    CHECK(dp_get("ps.refs", 0x20, &z) == PH_CODE_NOPOOL && *(uint32_t *)M(CTL + 0xe40) == 0);   /* not taken: withdrawn */
    CHECK(dp_get("ps.refs", 0x20, &z) == PH_CODE_NOPOOL);              /* (asked again at once: not yet) */
    g_now += 2; g_nc_ok = 1; CHECK(dp_get("ps.refs", 0x20, &z) == 0 && z == HEAP && g_ncalls == 2);
    M(CP_END - 1)[0] = 0x90; g_pid = 7; CHECK(cp_module() == -1 && cp_alloc("x", 64, 0, &d) == PH_CODE_NOPOOL);   /* a mismatch at first: maybe still loading, asked again */
    g_now += 10; CHECK(cp_module() == -1);                                                   /* (still inside CP_SETTLE) */
    g_now += 6; CHECK(cp_module() == 0 && cp_alloc("x", 64, 0, &d) == PH_CODE_NOPOOL);      /* stays past it: another build */
    puts("codepool: all passed"); return 0;
}
