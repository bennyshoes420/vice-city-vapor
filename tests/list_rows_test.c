/* list_rows_test.c - list rows (ui.list_view): phoned's row section (host.c "list rows") against a fake game - its control
 * block, the row objects the notify cave makes (AREQ 1, ASEL 2) and the always-on hook's row writes (r.asm, RREQ) - and the
 * client's phone_list_* / send_rows. tests/list_rows_test.py puts host.c's section in at @HOST@ and client.c's at @CLIENT@. */
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include "proto.h"
#include "phone.h"

static int g_quiet = 1;
static void L(const char *fmt, ...) { if (g_quiet) return; va_list ap; va_start(ap, fmt); vprintf(fmt, ap); va_end(ap); putchar('\n'); }
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fflush(stdout); _exit(1); } } while (0)

/* ---- the fake game: control block (with the row block past CTL_N), a script heap of objects, handle table ---- */
#define CTL 0x8073e000ull
#define HEAPB 0xf000100000ull
#define HTAB  0xf000000000ull          /* handle entries, 8 bytes each */
static uint8_t ctl[0x2000], heapm[0x10000], htab[0x1000];
#define AREQ  (CTL + 0xf80)
#define ATYPE (CTL + 0xf88)
#define ANAME (CTL + 0xf90)
#define AZERO (CTL + 0xfa8)
#define AINIT (CTL + 0xfb0)
#define ASEL  (CTL + 0x1058)
#define TREQ  (CTL + 0x500)
#define HSLOT3 (CTL + 0x750)
#define HOST_ID 0x50484f4eu
#define EV_FOCUS 0x984750e7u
#define PDIR "/nowhere"
#define MRETRY 5
#define MRETRY_S 5.0
#define NMODEL 7
enum { H_NT, H_LOAD, H_EV, H_WK, H_PP };
static unsigned g_hmask = 1u << H_PP; static int g_nt = 1, g_gbusy, g_gstate, g_ust[NMODEL] = {4, 4, 4, 4, 4, 4, 4}, g_live = 1, g_sock = -1, g_vmw = 1;
static uint64_t g_htype = 0x80000001000ull;   /* the models' class */
static uint8_t *mem(uint64_t a, size_t n) {
    if (a >= CTL && a + n <= CTL + sizeof ctl) return ctl + (a - CTL);
    if (a >= HEAPB && a + n <= HEAPB + sizeof heapm) return heapm + (a - HEAPB);
    if (a >= HTAB && a + n <= HTAB + sizeof htab) return htab + (a - HTAB);
    return NULL;
}
static int dr(uint64_t a, void *b, size_t n) { uint8_t *p = mem(a, n); if (!p) return -1; memcpy(b, p, n); return 0; }
static int dw(uint64_t a, const void *b, size_t n) { uint8_t *p = mem(a, n); if (!p) return -1; memcpy(p, b, n); return 0; }
static uint32_t rdw(uint64_t a) { uint32_t v = 0; dr(a, &v, 4); return v; }
static uint64_t rq(uint64_t a) { uint64_t v = 0; dr(a, &v, 8); return v; }
static int w32(uint64_t a, uint32_t v) { return dw(a, &v, 4); }
static int w64(uint64_t a, uint64_t v) { return dw(a, &v, 8); }
static int allz(const uint8_t *b, size_t n) { for (size_t i = 0; i < n; i++) if (b[i]) return 0; return 1; }
static int heap(uint64_t p) { return p >= 0xf000000000ull && p < 0xf100000000ull; }
static int ent_ok(uint64_t e) { uint64_t cur = e ? rq(e) : 0, p = cur & ((1ull << 56) - 1), ty = g_htype ? g_htype : rq(ATYPE);
    return (cur >> 56) && heap(p) && ty >> 40 == 0x8 && rq(p) == ty; }
static int live(void) { return g_live; }
static void waiting(const char *what, double since, double t) { (void)what; (void)since; (void)t; }
static int ctl_vm_writable(uint64_t a, size_t n) { (void)a; (void)n; return g_vmw; }
static uint32_t joaat(const char *s) { uint32_t h = 0; for (; *s; s++) { uint8_t c = (uint8_t)*s; if (c >= 'A' && c <= 'Z') c += 32; h += c; h += h << 10; h ^= h >> 6; } h += h << 3; h ^= h >> 11; h += h << 15; return h; }
static uint32_t joaat_cs(const char *s) { uint32_t h = 0; for (; *s; s++) { h += (uint8_t)*s; h += h << 10; h ^= h >> 6; } h += h << 3; h ^= h >> 11; h += h << 15; return h; }
static int g_lagged; static void lag_sent(void) { g_lagged++; }
static uint64_t handle_entry(uint64_t slot) { uint32_t idx = (rdw(slot) >> 4) & 0xffff; uint64_t e = HTAB + (uint64_t)idx * 8; return (rq(e) >> 56) ? e : 0; }
struct app { int used; char slug[24]; uint32_t token; struct sockaddr_in addr; };
static struct app A[PH_MAXAPPS]; static int g_active = -1;

/*@HOST@*/

/* ---- the fake caves ---- */
static int nobj, nhandle = 1, fail_alloc, cave_rows = 1, miss_obj = -1;
static uint32_t names[64];
static char texts[64][2][PH_ROWTEXT];   /* a row object's RawText fields, by object (heap slot) */
static int order[4096], norder;         /* the row writes in order: object << 4 | text << 3 | j */
static int focus_hist[64], nfocus;      /* PhoneList +8 as written */
static int obj_slot(uint64_t p) { return (int)((p - HEAPB) / 0x40); }
static void cave_alloc(void) {          /* nt.asm .alloc for ASEL 2: object of ATYPE, zeroed, AINIT, GC root in HSLOT3, published */
    if (rdw(AREQ) != 1) return;
    CHECK(rdw(ASEL) == 2);
    if (fail_alloc) { fail_alloc--; w32(AREQ, 4); return; }
    uint64_t p = HEAPB + (uint64_t)nobj * 0x40; names[nobj] = rdw(ANAME); nobj++;
    w64(p, rq(ATYPE)); uint8_t z[0x20] = {0}; dw(p + 8, z, rdw(AZERO) < 0x20 ? rdw(AZERO) : 0x20);
    uint64_t in[4]; dr(AINIT, in, sizeof in); if (in[0]) w64(p + in[0], in[1]); if (in[2]) w64(p + in[2], in[3]);
    uint32_t h = (uint32_t)nhandle++; w64(HTAB + h * 8, p | 1ull << 56); w32(HSLOT3, h << 4);
    w32(AREQ, 3);
}
#define RREQ_ (CTL + 0x1100)
static void cave_rowsvc(void) {         /* r.asm */
    if (!cave_rows || rdw(RREQ_) != 1) return;
    w32(RREQ_, 2);
    for (int k = 0; k < 16; k++) {
        uint32_t d = rdw(CTL + 0x1110 + k * 8), v = rdw(CTL + 0x1110 + k * 8 + 4);
        if (!d) continue;
        uint32_t o = d >> 16, f = d & 0xffff;
        uint64_t e = o < 33 ? rq(CTL + 0x1190 + o * 8) : 0;
        if (!e || !ent_ok(e) || (int)o == miss_obj || (f != 8 && f != 0x10 && f != 0x18 && f != 0x20)) { w32(CTL + 0x1108, rdw(CTL + 0x1108) + 1); continue; }
        uint64_t p = rq(e) & ((1ull << 56) - 1); int s = obj_slot(p), tx = !(f & 8), j = f >= 0x18;
        if (tx) { CHECK(v < 8); dr(CTL + 0x1300 + v * 0x80, texts[s][j], PH_ROWTEXT); texts[s][j][PH_ROWTEXT - 1] = 0; CHECK(strlen(texts[s][j]) < (8 - v) * 0x80u); }
        else { w64(p + f, v); if (o == 32 && f == 8) focus_hist[nfocus++] = (int)v; }
        if (norder < 4096) order[norder++] = (int)(o << 4 | tx << 3 | j);
    }
    w32(CTL + 0x1104, rdw(CTL + 0x1104) + 1); w32(RREQ_, 0);
}
static double now = 100;
static void run(int n) { for (int i = 0; i < n; i++) { now += 0.02; cave_alloc(); rows_tick(now); cave_rowsvc(); } }
static uint64_t obj(int o) { uint64_t e = rq(CTL + 0x1190 + o * 8); return e ? rq(e) & ((1ull << 56) - 1) : 0; }
static int64_t field(int o, int off) { return (int64_t)rq(obj(o) + off); }
static const char *text(int o, int j) { return texts[obj_slot(obj(o))][j]; }

/* ---- an app's messages, as the client builds them ---- */
static void row_msg(int k, uint32_t token, int row, int icon, int value, const char *t0, const char *t1) {
    struct ph_row m; memset(&m, 0, sizeof m); m.h.type = PH_ROW; m.h.token = token; m.row = (uint8_t)row; m.icon = icon; m.value = value;
    snprintf(m.text[0], PH_ROWTEXT, "%s", t0); snprintf(m.text[1], PH_ROWTEXT, "%s", t1);
    rows_receive(&A[k], k, sizeof m, &m);
}
static void rows_msg(int k, uint32_t token, uint32_t count, int focus, uint32_t fseq) {
    struct ph_rows m; memset(&m, 0, sizeof m); m.h.type = PH_ROWS; m.h.token = token; m.count = count; m.focus = focus; m.focus_seq = fseq;
    rows_receive(&A[k], k, sizeof m, &m);
}

/* ---- the client's list code (client.c), sending into a capture ---- */
static uint32_t g_caps, g_token = 77; static int g_needs;
static struct { int type, row; struct ph_row r; struct ph_rows s; } sent[256]; static int nsent;
static void hdr(struct ph_hdr *h, int type, size_t len) { memset(h, 0, sizeof *h); h->type = (uint8_t)type; h->ver = PH_VER; h->len = (uint16_t)len; h->token = g_token; }
static void tx(const void *m, size_t n) {
    const struct ph_hdr *h = m; CHECK(nsent < 256); sent[nsent].type = h->type;
    if (h->type == PH_ROW) { CHECK(n == sizeof(struct ph_row)); memcpy(&sent[nsent].r, m, n); sent[nsent].row = sent[nsent].r.row; }
    else { CHECK(h->type == PH_ROWS && n == sizeof(struct ph_rows)); memcpy(&sent[nsent].s, m, n); }
    nsent++;
}
#define APP_HAS_LIST 1
/*@CLIENT@*/

int main(void) {
    int rx = socket(AF_INET, SOCK_DGRAM, 0); struct sockaddr_in me; memset(&me, 0, sizeof me); me.sin_family = AF_INET; me.sin_addr.s_addr = htonl(0x7f000001);
    CHECK(rx >= 0 && !bind(rx, (struct sockaddr *)&me, sizeof me)); socklen_t ml = sizeof me; getsockname(rx, (struct sockaddr *)&me, &ml);
    g_sock = socket(AF_INET, SOCK_DGRAM, 0); CHECK(g_sock >= 0);
    for (int k = 0; k < 3; k++) { A[k].used = 1; snprintf(A[k].slug, sizeof A[k].slug, "app%d", k); A[k].token = 1000 + k; A[k].addr = me; }
    w64(ATYPE, g_htype); w32(AREQ, 9);

    /* nothing until an app has a list: no objects, no names taken */
    CHECK(rows_cap()); run(50); CHECK(nobj == 0);

    /* app 0 sends a list of 3 rows; it is on screen */
    g_active = 0;
    rows_msg(0, 1000, 3, -1, 0);
    row_msg(0, 1000, 0, 1, 5, "Apples", "first");
    row_msg(0, 1000, 1, 0, 6, "Bananas", "second");
    row_msg(0, 1000, 2, 4, 7, "Cherries", "third");
    run(200);
    CHECK(nobj == 33);                                   /* PhoneRow0..31, PhoneList: made once, named */
    CHECK(names[0] == joaat_cs("PhoneRow0") && names[31] == joaat_cs("PhoneRow31") && names[32] == joaat_cs("PhoneList"));
    CHECK(rdw(CTL + 0x110c) == HOST_ID);
    CHECK(field(0, 8) == 2 && field(1, 8) == 1 && field(2, 8) == 5);   /* 1 + icon: shown */
    CHECK(field(3, 8) == 0 && field(31, 8) == 0);                       /* hidden */
    CHECK(field(0, 0x18) == 5 && field(2, 0x18) == 7);
    CHECK(!strcmp(text(0, 0), "Apples") && !strcmp(text(2, 1), "third"));
    CHECK(field(32, 0x18) == 3 && field(32, 8) == 63);                  /* count; no selector move */
    CHECK(rdw(CTL + 0x1100) == 0);
    /* a row's ints never go in before its texts */
    for (int o = 0; o < 3; o++) { int first_int = -1, last_text = -1;
        for (int i = 0; i < norder; i++) if (order[i] >> 4 == o) { if (order[i] & 8) last_text = i; else if (first_int < 0) first_int = i; }
        CHECK(last_text >= 0 && first_int > last_text); }

    /* the same values again change nothing */
    int was = norder; rows_msg(0, 1000, 3, -1, 0); row_msg(0, 1000, 1, 0, 6, "Bananas", "second"); run(20); CHECK(norder == was);

    /* more text than one request holds (8 buffers): a row whose texts don't fit waits with its ints for the next one */
    { char s1[140]; memset(s1, 's', 130); s1[130] = 0; int mark = norder;
      row_msg(0, 1000, 0, 1, 15, "Apples+", s1); row_msg(0, 1000, 1, 0, 16, "Bananas+", s1); row_msg(0, 1000, 2, 4, 17, "Cherries+", s1); run(20);
      CHECK(field(2, 0x18) == 17 && strlen(text(2, 1)) == 130);
      for (int o = 0; o < 3; o++) { int first_int = -1, last_text = -1;
          for (int i = mark; i < norder; i++) if (order[i] >> 4 == o) { if (order[i] & 8) last_text = i; else if (first_int < 0) first_int = i; }
          CHECK(last_text >= 0 && first_int > last_text); }
      row_msg(0, 1000, 0, 1, 5, "Apples", "first"); row_msg(0, 1000, 1, 0, 6, "Bananas", "second"); row_msg(0, 1000, 2, 4, 7, "Cherries", "third"); run(20);
      was = norder; }

    /* fewer rows: row 2 hidden, its text left alone */
    rows_msg(0, 1000, 2, -1, 0); run(20);
    CHECK(field(2, 8) == 0 && field(32, 0x18) == 2 && !strcmp(text(2, 0), "Cherries"));
    for (int i = was; i < norder; i++) CHECK(order[i] >> 4 == 2 || order[i] >> 4 == 32);

    /* a long title (200 bytes) takes two text buffers */
    char lng[256]; memset(lng, 'x', 200); lng[200] = 0; row_msg(0, 1000, 0, 1, 5, lng, "first"); run(20);
    CHECK(strlen(text(0, 0)) == 200);

    /* the selector: none, the row, none again */
    nfocus = 0; rows_msg(0, 1000, 2, 1, 1); run(40);
    CHECK(nfocus == 2 && focus_hist[0] == 1 && focus_hist[1] == 63 && field(32, 8) == 63);
    rows_msg(0, 1000, 2, 1, 1); run(20); CHECK(nfocus == 2);           /* the same move again: nothing */

    /* an object the cave can't write (not live for a moment): skipped, counted, sent again */
    miss_obj = 1; row_msg(0, 1000, 1, 2, 60, "Bananas!", "second"); run(10);
    CHECK(rdw(CTL + 0x1108) > 0 && field(1, 0x18) == 6 && !g_rfail);
    miss_obj = -1; run(20);
    CHECK(field(1, 0x18) == 60 && field(1, 8) == 3 && !strcmp(text(1, 0), "Bananas!"));

    /* events: Cross / focus on row 1 go to the app on screen, as PH_EV_ROW / PH_EV_ROW_FOCUS with the row */
    uint32_t e4[4] = {0xc44a10d7u, joaat("PHONE_ROW_1"), 0, 0};
    CHECK(rows_event(e4));
    struct ph_event ev; CHECK(recv(rx, &ev, sizeof ev, 0) == sizeof ev && ev.ev == PH_EV_ROW && ev.pad[0] == 1 && ev.h.token == 1000);
    uint32_t f4[4] = {0xc44a10d7u, EV_FOCUS, joaat("phone_rowf_7"), 0};
    CHECK(rows_event(f4)); CHECK(recv(rx, &ev, sizeof ev, 0) == sizeof ev && ev.ev == PH_EV_ROW_FOCUS && ev.pad[0] == 7);
    uint32_t o4[4] = {0xc44a10d7u, EV_FOCUS, 0x12345678u, 0}; CHECK(!rows_event(o4));   /* a grid focus: not ours */
    /* app 1 on screen, without a list: the row event is still taken (never a grid focus), nothing sent */
    g_active = 1; CHECK(rows_event(f4)); CHECK(recv(rx, &ev, sizeof ev, MSG_DONTWAIT) < 0);

    /* app 2 with its own list: its rows go in; back to app 0: its rows again */
    rows_msg(2, 1002, 1, -1, 0); row_msg(2, 1002, 0, 3, 9, "Other", "app"); g_active = 2; run(30);
    CHECK(field(0, 8) == 4 && field(1, 8) == 0 && field(32, 0x18) == 1 && !strcmp(text(0, 0), "Other"));
    g_active = 0; run(30);
    CHECK(field(0, 8) == 2 && field(1, 8) == 3 && field(32, 0x18) == 2 && strlen(text(0, 0)) == 200);
    /* a new run of app 0 (another token) starts from nothing */
    A[0].token = 2000; rows_msg(0, 2000, 0, -1, 0); run(30); CHECK(field(0, 8) == 0 && field(32, 0x18) == 0);

    /* a new phoned in the same game adopts the objects (their names are taken) */
    int made = nobj; rows_game_reset(); g_rwant = 1; run(60); CHECK(nobj == made && g_rst[32] == 4);

    /* a new game: a block that isn't zero and isn't ours turns lists off (PH_CAP_ROWS gone) */
    memset(ctl + 0x1100, 0, 0x700); ctl[0x1500] = 1; rows_game_reset(); run(10);
    CHECK(g_rblk == -1 && !rows_cap() && nobj == made);
    /* ... and one that isn't writable */
    memset(ctl + 0x1100, 0, 0x700); g_vmw = 0; rows_game_reset(); run(10); CHECK(!rows_cap()); g_vmw = 1;
    /* allocation failures: retried, then lists off for this game */
    memset(ctl + 0x1100, 0, 0x700); rows_game_reset(); fail_alloc = 100; now += 100; for (int i = 0; i < 40; i++) { now += 6; cave_alloc(); rows_tick(now); }
    CHECK(g_rfail && !rows_cap()); fail_alloc = 0;
    /* the always-on hook off: no lists */
    memset(ctl + 0x1100, 0, 0x700); rows_game_reset(); g_hmask = 0; CHECK(!rows_cap()); g_hmask = 1u << H_PP; CHECK(rows_cap());
    /* phoned/no_rows: nothing at all */
    g_rows_off = 1; CHECK(!rows_cap()); int n0 = nobj; run(50); CHECK(nobj == n0); g_rows_off = 0;

    /* ---- the client ---- */
    g_caps = 0; phone_list_count(0, 3); phone_list_row(0, 0, 1, "A", "a"); send_rows(0); CHECK(nsent == 0);   /* an older host: nothing */
    CHECK(!phone_lists_supported());
    g_caps = PH_CAP_ROWS; CHECK(phone_lists_supported());
    send_rows(0); CHECK(nsent == 2 && sent[0].type == PH_ROW && sent[0].row == 0 && !strcmp(sent[0].r.text[0], "A") && sent[1].type == PH_ROWS && sent[1].s.count == 3);
    nsent = 0; send_rows(0); CHECK(nsent == 0);                                 /* nothing changed */
    for (int i = 0; i < 20; i++) { char t[8]; snprintf(t, sizeof t, "r%d", i); phone_list_row(0, i, 0, t, ""); }
    send_rows(0); CHECK(nsent == 8); nsent = 0; send_rows(0); CHECK(nsent == 8); nsent = 0; send_rows(0); CHECK(nsent == 4 && sent[3].type == PH_ROW);
    nsent = 0; send_rows(1); CHECK(nsent == 21);                                /* all: every row set, then the count */
    nsent = 0; g_token = 78; send_rows(0); CHECK(nsent == 21);                  /* a new registration: all */
    nsent = 0; phone_list_focus(0, 4); send_rows(0); CHECK(nsent == 1 && sent[0].s.focus == 4 && sent[0].s.focus_seq == 1);
    nsent = 0; phone_list_focus(0, 4); send_rows(0); CHECK(nsent == 1 && sent[0].s.focus_seq == 2);   /* the same row again: a new move */
    nsent = 0; phone_list_count(0, 99); send_rows(0); CHECK(sent[0].s.count == PH_ROWS_MAX);
    nsent = 0; phone_list_row(0, 32, 0, "x", "x"); phone_list_row(1, 0, 0, "x", "x"); phone_list_value(0, -1, 3); send_rows(0); CHECK(nsent == 0);
    char u[300]; memset(u, 'a', sizeof u); memcpy(u + 254, "\xc3\xa9", 2); u[299] = 0;   /* cut at a character */
    nsent = 0; phone_list_row(0, 0, 0, u, ""); send_rows(0); CHECK(nsent == 1 && strlen(sent[0].r.text[0]) == 254);
    nsent = 0; phone_list_value(0, 0, 42); send_rows(0); CHECK(nsent == 1 && sent[0].r.value == 42);
    g_needs = 1; nsent = 0; phone_list_value(0, 0, 43); send_rows(0); CHECK(nsent == 0); g_needs = 0;   /* the Needs screen: no rows */
    puts("list rows: ok");
    return 0;
}
