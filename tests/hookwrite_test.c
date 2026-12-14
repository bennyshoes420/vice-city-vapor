/* hookwrite_test.c - phoned's hook-site writes (host.c hk_*, PH_HOOKW) on a made-up game: its code around a site,
 * phoned's code module, CTL. tests/hookwrite_test.py puts host.c's functions in at @BODY@ and runs it. */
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
#define TXT 0x1f48000ull    /* some of the game's code: FruityMusic's song-line site (RADIO_STATION_TRACK 0x1f482b0) is in it */
static pid_t g_pid = 5; static uint64_t g_cr3 = 1;
static double g_now = 1000; static double phone_now(void) { return g_now; }
static uint8_t mem[0x805b0000 - 0x805ac000], ctl[0x1000], modhead[0x40], txt[0x1000];
static int allz(const uint8_t *b, size_t n) { for (size_t i = 0; i < n; i++) if (b[i]) return 0; return 1; }
static uint32_t g_session = 42;
static uint8_t pad_site[16] = {0x81,0xe1,0,1,0,0,0x0f,0xb7,0xc0,9,0xc8,9,0xd0,0x89,0x43,0x30};
static uint8_t *M(uint64_t a) {
    if (a >= 0x805ac000 && a < 0x805b0000) return mem + (a - 0x805ac000);
    if (a >= CTL && a < CTL + 0x1000) return ctl + (a - CTL);
    if (a >= 0x801a0000 && a < 0x801a0040) return modhead + (a - 0x801a0000);
    if (a >= 0x8812650 && a < 0x8812660) return pad_site + (a - 0x8812650);
    if (a >= TXT && a < TXT + 0x1000) return txt + (a - TXT);
    printf("FAIL: bad address %#llx\n", (unsigned long long)a); exit(1);
}
/* every store into the game's code: one aligned 8-byte word (a running thread never sees half a jump) */
static int g_stores, g_badstores, g_drop;
static int prw(uint64_t a, void *b, size_t n, int w) {
    if (!w) { memcpy(b, M(a), n); return 0; }
    g_stores++; if (a >= TXT && a < TXT + 0x1000 && (n != 8 || a % 8)) g_badstores++;
    if (!g_drop) memcpy(M(a), b, n);   /* g_drop: a write that doesn't take */
    return 0;
}
static int dr(uint64_t a, void *b, size_t n) { memcpy(b, M(a), n); return 0; }
static int dw(uint64_t a, const void *b, size_t n) { memcpy(M(a), b, n); return 0; }
static uint32_t rdw(uint64_t a) { uint32_t v = 0; dr(a, &v, 4); return v; }
static uint64_t rq(uint64_t a) { uint64_t v = 0; dr(a, &v, 8); return v; }
static int w32(uint64_t a, uint32_t v) { return dw(a, &v, 4); }
static int w64(uint64_t a, uint64_t v) { return dw(a, &v, 8); }
enum { H_PP = 4 }; static unsigned g_hmask = 1u << H_PP; static int g_nt = 1, g_sock = -1;   /* the native-call queue's */
static int live(void) { return 1; }
#define NC_SETTLE_S 0
static char *fb_slurp(const char *p, size_t mx, size_t *n) { FILE *f = fopen(p, "r"); if (!f) return 0; char *b = calloc(1, mx + 1); fread(b, 1, mx, f); fclose(f); return b; }
static struct ph_codeack g_ack; static int g_acks;   /* cp_request's answer */
static ssize_t fake_sendto(int s, const void *b, size_t n, int f, const struct sockaddr *to, socklen_t tl) {
    if (n == sizeof g_ack) { memcpy(&g_ack, b, n); g_acks++; } return (ssize_t)n; }
#define sendto fake_sendto
/*@BODY@*/
#undef sendto

#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); return 1; } } while (0)
static int ask(const char *tag, uint64_t addr, const void *nw, const void *old, uint32_t n, size_t len) {   /* as fb_hook_write sends it */
    struct ph_hookw q; memset(&q, 0, sizeof q); q.h.type = PH_HOOKW; q.h.token = 77; strncpy(q.tag, tag, sizeof q.tag - 1);
    q.addr = addr; q.n = n; memcpy(q.data, nw, n); memcpy(q.old, old, n);
    struct sockaddr_in to; memset(&to, 0, sizeof to); int k = g_acks;
    cp_request((const struct ph_code *)&q, (ssize_t)len, &to);
    return g_acks == k + 1 && g_ack.h.type == PH_CODEACK && g_ack.h.token == 77 && !strcmp(g_ack.tag, tag) ? g_ack.status : 99;
}
int main(void) {
    remove("tests/build/code"); remove("tests/build/hooks"); g_ncon = 1;
    static const uint8_t sig[16] = {0x48,0x83,0x3d,0xc2,0xe0,0x18,0x00,0x00,0x75,0xac,0xeb,0xb6,0x31,0xdb,0xeb,0xe7};
    static const uint8_t pro[4] = {0x55, 0x48, 0x89, 0xe5};
    static const uint8_t prolog[8] = {0x55,0x48,0x89,0xe5,0x41,0x56,0x53,0x48};   /* the site's own bytes */
    for (int i = 0; i < 0x1000; i++) txt[i] = (uint8_t)(i * 7 + 1);
    const uint64_t site = TXT + 0x2b0; memcpy(M(site), prolog, 8);
    uint8_t jmp[8] = {0xe9, 0x10, 0x20, 0x30, 0x40, 0x90, 0x90, 0x48}, jmp2[8] = {0xe9, 1, 2, 3, 4, 0x90, 0x90, 0x48}, other[8] = {0xe9, 9, 9, 9, 9, 0x56, 0x53, 0x48};
    uint64_t blk = 0;

    CHECK(hk_write("fm.song", site, jmp, prolog, 8) == PH_CODE_NOPOOL);   /* the game's module not checked yet: nothing written */
    memcpy(M(0x801a0010), pro, 4); memcpy(M(CP_END - 16), sig, 16); CHECK(cp_module() == 1);
    CHECK(cp_alloc("fm.cave", 64, site, &blk) == 0);

    /* compare and write: the old bytes there -> written in one aligned store, read back, the site now ours */
    CHECK(hk_write("fm.song", site, jmp, other, 8) == PH_CODE_BUSY && !memcmp(M(site), prolog, 8));   /* old isn't there */
    g_stores = 0; CHECK(hk_write("fm.song", site, jmp, prolog, 8) == 0 && !memcmp(M(site), jmp, 8) && g_hkn == 1 && g_stores == 1);
    g_stores = 0; CHECK(hk_write("fm.song", site, jmp, prolog, 8) == 0 && g_stores == 0 && g_hkn == 1);   /* again: done, nothing written */
    CHECK(hk_write("fm.song", site, jmp2, jmp, 8) == 0 && !memcmp(M(site), jmp2, 8) && g_hkn == 1);        /* its own jump replaced */
    /* one tag per range */
    CHECK(hk_write("other", site, other, jmp2, 8) == PH_CODE_BUSY && !memcmp(M(site), jmp2, 8));
    CHECK(hk_write("other", site + 4, other, jmp2 + 4, 4) == PH_CODE_BUSY);                                 /* overlapping it */
    CHECK(hk_write("fm.song", site, jmp2, jmp, 5) == PH_CODE_BAD);                                         /* its own, another size */
    /* a phoned taking over keeps the ledger */
    g_hkpid = -1; g_hkn = 0;
    CHECK(hk_write("other", site, other, jmp2, 8) == PH_CODE_BUSY && g_hkn == 1);
    /* the original back: released, free for others */
    CHECK(hk_write("fm.song", site, prolog, jmp2, 8) == 0 && !memcmp(M(site), prolog, 8) && g_hkn == 0);
    CHECK(hk_write("other", site, other, prolog, 8) == 0 && !memcmp(M(site), other, 8) && g_hkn == 1);
    /* chained: another mod's jump there; ours over it (old = theirs), then theirs back (released) */
    CHECK(hk_write("fm.song", site, jmp, other, 8) == PH_CODE_BUSY);   /* (still "other"'s range in the ledger) */
    CHECK(hk_write("other", site, prolog, other, 8) == 0 && g_hkn == 0);
    memcpy(M(site), other, 8);                                         /* a mod that writes the site itself (not through phoned) */
    CHECK(hk_write("fm.song", site, jmp, other, 8) == 0 && !memcmp(M(site), jmp, 8) && g_hkn == 1);
    CHECK(hk_write("fm.song", site, other, jmp, 8) == 0 && !memcmp(M(site), other, 8) && g_hkn == 0);     /* theirs back */
    /* a 5-byte jmp in an aligned word: only its bytes change, the word goes in whole */
    const uint64_t s5 = TXT + 0x400; uint8_t was[8], j5[5] = {0xe9, 0xaa, 0xbb, 0xcc, 0xdd};
    memcpy(was, M(s5), 8); g_stores = 0;
    CHECK(hk_write("fm.five", s5 + 1, j5, was + 1, 5) == 0 && M(s5)[0] == was[0] && !memcmp(M(s5 + 1), j5, 5) && !memcmp(M(s5 + 6), was + 6, 2) && g_stores == 1);
    CHECK(hk_write("fm.five", s5 + 1, was + 1, j5, 5) == 0 && !memcmp(M(s5), was, 8) && g_hkn == 0);
    /* never across a word: refused, nothing written */
    memcpy(was, M(TXT + 0x5fe), 8);
    CHECK(hk_write("fm.wg", TXT + 0x5fe, j5, was, 5) == PH_CODE_BAD && !memcmp(M(TXT + 0x5fe), was, 5));
    CHECK(hk_write("fm.big", TXT + 0x600, j5, was, 9) == PH_CODE_BAD && hk_write("fm.big", TXT + 0x600, j5, was, 17) == PH_CODE_BAD);
    CHECK(hk_write("fm.zero", TXT + 0x600, j5, was, 0) == PH_CODE_BAD && hk_write("bad tag", TXT + 0x600, j5, was, 4) == PH_CODE_BAD);
    /* only the game's code */
    CHECK(hk_write("fm.x", 0x3ffff8, jmp, prolog, 8) == PH_CODE_RANGE);              /* below the eboot */
    CHECK(hk_write("fm.x", 0x93692d8, jmp, prolog, 8) == PH_CODE_RANGE);             /* runs past its code */
    CHECK(hk_write("fm.x", 0x9369b00, jmp, prolog, 8) == PH_CODE_RANGE);             /* the padding: other mods' caves */
    CHECK(hk_write("fm.x", 0xa5bdfe0, jmp, prolog, 8) == PH_CODE_RANGE);             /* read-only data: fb_rodata_write */
    CHECK(hk_write("fm.x", blk, jmp, prolog, 8) == PH_CODE_RANGE);                   /* a code-space block: fb_code_write */
    CHECK(hk_write("fm.x", 0x805ae000, jmp, prolog, 8) == PH_CODE_RANGE && hk_write("fm.x", 0x805ae108, jmp, prolog, 8) == PH_CODE_RANGE);   /* springboards (host.c SPRING, SPRING2) */
    /* phoned's own hook sites (and the code after each that it checks): never */
    CHECK(hk_write("fm.x", SITE, jmp, prolog, 8) == PH_CODE_BUSY && hk_write("fm.x", ESITE - 4, jmp, prolog, 8) == PH_CODE_BUSY);
    CHECK(hk_write("fm.x", WSITE + 8 + 60, jmp, prolog, 4) == PH_CODE_BUSY && hk_write("fm.x", NSITE, jmp, prolog, 1) == PH_CODE_BUSY);
    CHECK(hk_write("fm.x", PSITE, jmp, prolog, 8) == PH_CODE_BUSY && hk_write("fm.x", PSITE_025 + 8, jmp, prolog, 8) == PH_CODE_BUSY);
    /* a write that doesn't take: said, not owned */
    memcpy(M(site), prolog, 8); g_drop = 1;
    CHECK(hk_write("fm.song", site, jmp, prolog, 8) == PH_CODE_WRITE && g_hkn == 0); g_drop = 0;
    /* through the message (cp_request), as fbcode.h sends it */
    CHECK(ask("fm.song", site, jmp, prolog, 8, sizeof(struct ph_hookw)) == 0 && g_ack.addr == site && g_ack.len == 8 && g_ack.game == 5 && !memcmp(M(site), jmp, 8));
    CHECK(ask("fm.song", site, prolog, jmp, 8, sizeof(struct ph_hookw) - 1) == PH_CODE_BAD && !memcmp(M(site), jmp, 8));   /* cut short */
    CHECK(ask("other", site, other, jmp, 8, sizeof(struct ph_hookw)) == PH_CODE_BUSY);
    CHECK(ask("fm.song", site, prolog, jmp, 8, sizeof(struct ph_hookw)) == 0 && !memcmp(M(site), prolog, 8) && g_hkn == 0);
    /* The pad hook checks the entire replay span, relocates both jumps and adopts only identical code. */
    pad_site[15] ^= 1;
    CHECK(!options_attach() && pad_site[0] == 0x81);
    pad_site[15] ^= 1;
    CHECK(options_attach() && pad_site[0] == 0xe9 && pad_site[5] == 0x90 && pad_site[6] == 0x0f);
    uint64_t cave = OPT_SITE + 5 + (int32_t)rdw(OPT_SITE + 1);
    uint64_t end = cave + strlen(OPTIONS_HEX) / 2;
    CHECK(end + (int32_t)rdw(end - 4) == OPT_SITE + 16);   /* (and no data in the execute-only block: the CTL address is a movabs) */
    CHECK(!rq(OPT_CTL) && rdw(OPT_CTL + 16) == g_session);
    g_stores = 0;
    CHECK(options_attach() && !g_stores);
    *M(cave) ^= 1;
    CHECK(!options_attach() && !g_stores);
    /* a new game: the old game's ledger isn't this one's */
    CHECK(hk_write("fm.song", site, jmp, prolog, 8) == 0 && g_hkn == 2);
    g_pid = 6; CHECK(hk_write("other", site, other, jmp, 8) == 0 && g_hkn == 1 && !strcmp(g_hk[0].tag, "other"));
    g_cr3 = 0; CHECK(hk_write("other", site, jmp, other, 8) == PH_CODE_NOGAME);
    CHECK(g_badstores == 0);
    puts("hookwrite: all passed"); return 0;
}
