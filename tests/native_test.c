/* native_test.c - phoned's native-call queue (host.c nq_* / nc_*) against a fake game: its control block and the two
 * caves that serve it (nt.asm .ncall for NCREQ 1, pp.asm for NCREQ 4), with real clients (fbcode.h fb_native_ex, client.c
 * phone_native) talking to it over UDP. tests/native_test.py puts host.c's queue in at @HOST@ and client.c's phone_native at
 * @CLIENT@, builds with its own PH_PORT and runs it. */
#include <assert.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/types.h>
#include <sys/time.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include "proto.h"
#include "fbcode.h"

static int g_quiet;
#define L(...) do { if (!g_quiet) { printf(__VA_ARGS__); putchar('\n'); fflush(stdout); } } while (0)
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fflush(stdout); _exit(1); } } while (0)
static double phone_now(void) { struct timeval tv; gettimeofday(&tv, NULL); return tv.tv_sec + tv.tv_usec / 1e6; }

/* ---- the fake game: its control block, and who may write the NC part of it ---- */
#define CTL 0x8073e000ull
static uint8_t ctl[0x1000];
static pid_t g_pid = 100; static uint64_t g_cr3 = 1;
enum { H_PP = 4 }; static unsigned g_hmask = 1u << H_PP; static int g_nt = 1, g_sock = -1;
static int live(void) { return 1; }   /* the game in play (host.c live()): apps' calls may run */
#define NC_SETTLE_S 0
static uint32_t *U32(uint32_t off) { return (uint32_t *)(ctl + off); }
static uint64_t *U64(uint32_t off) { return (uint64_t *)(ctl + off); }
static int g_raw;   /* a test plays an old payload that writes the block itself: its writes don't count as phoned's */
static int dr(uint64_t a, void *b, size_t n) { CHECK(a >= CTL && a + n <= CTL + sizeof ctl); memcpy(b, ctl + (a - CTL), n); return 0; }
static int dw(uint64_t a, const void *b, size_t n) {
    CHECK(a >= CTL && a + n <= CTL + sizeof ctl);
    uint32_t off = (uint32_t)(a - CTL), req = *U32(FB_NC_REQ);
    int nc = (off >= FB_NC_ARGS && off < FB_NC_ARGS + 128) || (off >= FB_NC_REQ && off < FB_NC_SEEN);
    /* the one rule: phoned never writes the NC block while a call is in it (1 / 2 / 4), except to withdraw it (REQ 0)
     * while not taken */
    if (nc && !g_raw && req != 0 && req != 3 && !(off == FB_NC_REQ && n == 4 && *(const uint32_t *)b == 0 && req != 2)) {
        printf("FAIL: phoned wrote %#x (%zu bytes) while NCREQ is %u\n", off, n, req); fflush(stdout); _exit(1); }
    memcpy(ctl + off, b, n); return 0;
}
static uint32_t rdw(uint64_t a) { uint32_t v = 0; dr(a, &v, 4); return v; }
static uint64_t rq(uint64_t a) { uint64_t v = 0; dr(a, &v, 8); return v; }
static int w32(uint64_t a, uint32_t v) { return dw(a, &v, 4); }
static int w64(uint64_t a, uint64_t v) { return dw(a, &v, 8); }

/*@HOST@*/

/* ---- the caves: NCREQ 1 while the phone is out, NCREQ 4 on any script (or NCSID's) while the hook runs ----
 * Fake natives: FN_SUM (ret = fn ^ a0 + a1, a15 = a0: the arguments came with their call), FN_SLOW (taken, then done
 * only once slow_release is set), FN_RAW (an old payload's). Every call taken is counted once. */
#define FN_SUM  0x7000100ull
#define FN_SLOW 0x7000200ull
#define FN_RAW  0x7000300ull
static int phone_out = 1, hook_on = 1, slow_release, runs, script = 0x55;
static void cave_step(void) {
    uint32_t r = *U32(FB_NC_REQ);
    if (r == 2) {   /* a slow call in progress */
        if (*U64(FB_NC_FN) == FN_SLOW && slow_release) { *U64(FB_NC_RET) = 0x51; (*U32(FB_NC_DONE))++; *U32(FB_NC_REQ) = 3; }
        return;
    }
    (*U32(FB_NC_BEAT))++;
    if (!((r == 1 && phone_out) || (r == 4 && hook_on && (!*U32(FB_NC_SID) || *U32(FB_NC_SID) == (uint32_t)script)))) return;
    *U32(FB_NC_REQ) = 2; runs++;
    if (r == 4) { *U32(FB_NC_WHO) = script; *U32(FB_NC_VIA) = 2; }
    uint64_t fn = *U64(FB_NC_FN), *a = U64(FB_NC_ARGS);
    if (fn == FN_SLOW) return;
    U64(FB_NC_RET)[0] = (fn ^ a[0]) + a[1]; U64(FB_NC_RET)[1] = *U32(FB_NC_ARGC); a[15] = a[0];
    (*U32(FB_NC_DONE))++; *U32(FB_NC_REQ) = 3;
}
/* phoned's loop: its messages, one step of the queue, then the game runs a frame */
static void host_pass(void) {
    union { struct ph_hdr h; struct ph_native q; uint8_t b[512]; } m; struct sockaddr_in from; socklen_t fl;
    for (;;) {
        fl = sizeof from; ssize_t n = recvfrom(g_sock, &m, sizeof m, MSG_DONTWAIT, (struct sockaddr *)&from, &fl);
        if (n < (ssize_t)sizeof m.h) break;
        if (m.h.type == PH_NATIVE) nq_request(&m.q, n, &from);
    }
    nq_tick(phone_now()); cave_step();
}
static void run_for(double s) { double end = phone_now() + s; while (phone_now() < end) { host_pass(); usleep(2000); } }

/* ---- clients ---- */
struct job { const char *slug; unsigned flags; uint64_t fn; int n, ok, st[64]; uint64_t ret[64][3]; uint64_t base; pthread_t th; volatile int done; };
static void *client(void *x) {
    struct job *j = x;
    for (int i = 0; i < j->n; i++) {
        uint64_t a[2] = {j->base + (uint64_t)i, 7}, out[16];
        j->st[i] = fb_native_ex(j->slug, j->fn, a, 2, j->ret[i], j->flags, 0, out, NULL);
        if (j->st[i] == PH_NATIVE_OK && j->ret[i][0] == ((j->fn ^ a[0]) + 7) && j->ret[i][1] == 2 && out[15] == a[0]) j->ok++;
    }
    j->done = 1; return NULL;
}
static void start(struct job *j) { j->done = 0; j->ok = 0; pthread_create(&j->th, NULL, client, j); }
static void finish(struct job *j) { while (!j->done) { host_pass(); usleep(1000); } pthread_join(j->th, NULL); }

/* ---- client.c's phone_native, with what it uses ---- */
#include "phone.h"
#define APP_SLUG "nativeapp"
#define APP_GAME "01.002.001"
static int g_game, g_sup = -1;
int phone_game_supported(void) { return g_sup; }
void phone_log(const char *fmt, ...) { if (g_quiet) return; va_list ap; va_start(ap, fmt); vprintf(fmt, ap); va_end(ap); putchar('\n'); }
/*@CLIENT@*/
static uint32_t g_caps; static int g_capsknown;
struct pjob { int st; uint64_t ret[3]; pthread_t th; volatile int done; };
static void *pclient(void *x) { struct pjob *j = x; uint64_t a[2] = {1, 2}; j->st = phone_native(FN_SUM, a, 2, j->ret, PHONE_NATIVE_ANY_TIME); j->done = 1; return NULL; }

int main(void) {
    g_sock = socket(AF_INET, SOCK_DGRAM, 0);
    struct sockaddr_in me; memset(&me, 0, sizeof me); me.sin_family = AF_INET; me.sin_port = htons(PH_PORT); me.sin_addr.s_addr = htonl(0x7f000001);
    CHECK(g_sock >= 0 && !bind(g_sock, (struct sockaddr *)&me, sizeof me));
    g_ncon = 1;

    /* 1. two apps (one phone-only, one any time) and phoned's own calls at once: every call answered with its own
     *    results, each run once, phoned never writing over a call in the block */
    struct job A = {"appA", PH_NATIVE_ANY_TIME, FN_SUM, 25}, B = {"appB", 0, FN_SUM, 25};
    A.base = 0x1000; B.base = 0x2000;
    start(&A); start(&B);
    int own_ok = 0, own_n = 0; uint32_t h = 0; uint64_t oa[16];
    while (!A.done || !B.done) {
        if (!h && own_n < 20) { memset(oa, 0, sizeof oa); oa[0] = 0x3000 + (uint64_t)own_n; oa[1] = 7; h = nq_own(FN_SUM, oa, 2, own_n & 1 ? PH_NATIVE_ANY_TIME : 0, 3); CHECK(h); own_n++; }
        host_pass();
        if (h) { uint64_t r[3], ao[16]; int rc = nq_own_poll(h, r, ao);
            if (rc != NQ_PENDING) { CHECK(rc == PH_NATIVE_OK && r[0] == ((FN_SUM ^ (0x3000 + (uint64_t)own_n - 1)) + 7) && ao[15] == 0x3000 + (uint64_t)own_n - 1); own_ok++; h = 0; } }
        usleep(500);
    }
    pthread_join(A.th, NULL); pthread_join(B.th, NULL);
    printf("two apps + phoned: %d + %d + %d calls ok, %d run\n", A.ok, B.ok, own_ok, runs);
    CHECK(A.ok == 25 && B.ok == 25 && own_ok == own_n && runs == 50 + own_n);
    CHECK(*U32(FB_NC_REQ) == 0 && g_nc.phase == NC_IDLE);

    /* 2. a phone-only call with the phone put away: withdrawn after its timeout, the block free, the next call fine */
    phone_out = 0; runs = 0;
    struct job C = {"appC", PH_NATIVE_WAIT(1), FN_SUM, 1}; C.base = 0x4000;
    double t0 = phone_now(); start(&C); finish(&C);
    printf("withdrawn after %.2f s: status %d\n", phone_now() - t0, C.st[0]);
    CHECK(C.st[0] == PH_NATIVE_TIMEOUT && runs == 0 && *U32(FB_NC_REQ) == 0 && g_nc.phase == NC_IDLE);
    phone_out = 1; C.flags = 0; start(&C); finish(&C); CHECK(C.ok == 1);

    /* 3. a call taken just as it is withdrawn: its result still counts (NQ_SETTLE) */
    phone_out = 0; C.flags = PH_NATIVE_WAIT(1); start(&C);
    while (g_nc.phase != NC_SETTLE) { host_pass(); usleep(1000); }
    *U32(FB_NC_REQ) = 1; phone_out = 1; cave_step(); phone_out = 0;   /* (the cave had it before the withdrawal landed) */
    finish(&C); CHECK(C.ok == 1); phone_out = 1;

    /* 4. the game changes mid-call: the running call and the queued ones end with NOGAME, the new game starts clean */
    struct job S = {"slow", PH_NATIVE_ANY_TIME, FN_SLOW, 1}, Q = {"queued", PH_NATIVE_ANY_TIME, FN_SUM, 1};
    start(&S); while (*U32(FB_NC_REQ) != 2) { host_pass(); usleep(1000); }
    start(&Q); run_for(0.3); CHECK(!Q.done);
    g_pid = 101; nq_game_gone(); memset(ctl, 0, sizeof ctl);   /* (main: the new process; its hooks go in, then g_ncon) */
    finish(&S); finish(&Q);
    printf("game change: running %d, queued %d\n", S.st[0], Q.st[0]);
    CHECK(S.st[0] == PH_NATIVE_NOGAME && Q.st[0] == PH_NATIVE_NOGAME);
    start(&Q); finish(&Q); CHECK(Q.st[0] == PH_NATIVE_NOGAME);   /* hooks not in yet: refused at once */
    g_ncon = 1; start(&Q); finish(&Q); CHECK(Q.ok == 1);

    /* 5. a call taken and never done: TIMEOUT to the app, the block held (nothing written over it) until the cave is done */
    slow_release = 0; S.flags = PH_NATIVE_ANY_TIME | PH_NATIVE_WAIT(1); start(&S);
    while (*U32(FB_NC_REQ) != 2) { host_pass(); usleep(1000); }
    Q.base = 0x5000; start(&Q);
    finish(&S); CHECK(S.st[0] == PH_NATIVE_TIMEOUT && g_nc.phase == NC_HELD && *U32(FB_NC_REQ) == 2 && !Q.done);
    slow_release = 1; finish(&Q); CHECK(Q.ok == 1 && g_nc.phase == NC_IDLE); slow_release = 0;

    /* 6. an old payload writing the block itself (PedSwitcher 0.1.5): phoned waits for its call and leaves its result
     *    to it for a moment */
    g_raw = 1; *U64(FB_NC_FN) = FN_RAW; *U64(FB_NC_ARGS) = 9; U64(FB_NC_ARGS)[1] = 0; *U32(FB_NC_ARGC) = 1; *U32(FB_NC_REQ) = 1; g_raw = 0;
    phone_out = 0; Q.flags = PH_NATIVE_ANY_TIME; start(&Q); run_for(0.3); CHECK(!Q.done && *U64(FB_NC_FN) == FN_RAW);
    phone_out = 1; host_pass(); CHECK(*U32(FB_NC_REQ) == 3 && *U64(FB_NC_RET) == (FN_RAW ^ 9));   /* its result, not ours */
    run_for(0.05); CHECK(*U64(FB_NC_RET) == (FN_RAW ^ 9));
    finish(&Q); CHECK(Q.ok == 1);

    /* 7. a full queue: BUSY; a bad request: BAD */
    phone_out = 0; uint32_t hs[NQ_N]; memset(oa, 0, sizeof oa);
    for (int i = 0; i < NQ_N; i++) CHECK((hs[i] = nq_own(FN_SUM, oa, 1, 0, 30)));
    CHECK(!nq_own(FN_SUM, oa, 1, 0, 30));
    struct job F = {"full", 0, FN_SUM, 1}; start(&F); finish(&F); CHECK(F.st[0] == PH_NATIVE_BUSY);
    F.fn = 0; start(&F); finish(&F); CHECK(F.st[0] == PH_NATIVE_BAD);
    g_pid = 102; nq_game_gone(); memset(ctl, 0, sizeof ctl); g_ncon = 1; phone_out = 1;
    for (int i = 0; i < NQ_N; i++) CHECK(nq_own_poll(hs[i], NULL, NULL) == PH_NATIVE_NOGAME);

    /* 8. phone_native: the app side's own checks, then a call */
    struct pjob P = {0};
    CHECK(phone_native(FN_SUM, NULL, 0, NULL, 0) == PHONE_NATIVE_NOGAME);             /* no game yet */
    g_game = 102; g_sup = 0; CHECK(phone_native(FN_SUM, NULL, 0, NULL, 0) == PHONE_NATIVE_WRONG_GAME);   /* App(game=): another build */
    g_sup = -1; CHECK(phone_native(FN_SUM, NULL, 0, NULL, 0) == PHONE_NATIVE_WRONG_GAME);                /* ... or not known */
    g_sup = 1; g_capsknown = 1; g_caps = PH_CAP_EXT; CHECK(phone_native(FN_SUM, NULL, 0, NULL, 0) == PHONE_NATIVE_OLDHOST);
    g_caps |= PH_CAP_NATIVE; pthread_create(&P.th, NULL, pclient, &P);
    while (!P.done) { host_pass(); usleep(1000); }
    pthread_join(P.th, NULL); CHECK(P.st == PHONE_NATIVE_OK && P.ret[0] == ((FN_SUM ^ 1) + 2));

    /* 9. an older phoned (answers PH_RESET to what it doesn't know): OLDHOST; none at all: NOHOST */
    g_quiet = 1;
    struct job O = {"old", 0, FN_SUM, 1}; start(&O);
    while (!O.done) {
        union { struct ph_hdr h; uint8_t b[512]; } m; struct sockaddr_in from; socklen_t fl = sizeof from;
        ssize_t n = recvfrom(g_sock, &m, sizeof m, MSG_DONTWAIT, (struct sockaddr *)&from, &fl);
        if (n >= (ssize_t)sizeof m.h) { m.h.type = PH_RESET; sendto(g_sock, &m, sizeof m.h, 0, (struct sockaddr *)&from, fl); }
        usleep(1000);
    }
    pthread_join(O.th, NULL); CHECK(O.st[0] == PH_NATIVE_OLDHOST);
    close(g_sock); t0 = phone_now(); start(&O); pthread_join(O.th, NULL);
    CHECK(O.st[0] == PH_NATIVE_NOHOST && phone_now() - t0 < 5);
    puts("native calls: all passed");
    return 0;
}
