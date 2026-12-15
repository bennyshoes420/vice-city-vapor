// fbcode.h - code (and data) space in the game for a payload's own hooks, from FruitBasket's phone host (phoned 0.2+).
//
// The game's code padding (the end of the eboot's .text) is shared by many mods (VI-Patch, frame generation, ...) that
// each pick fixed places in it, so two of them can pick the same bytes. Ask phoned instead: it hands out blocks from
// the free end of another game module's code, keeps a ledger per game process and never gives the same bytes twice.
//
//   int st; uint64_t at = fb_code_alloc("myapp.hook", 120, site, &st);   // 0: no block (st: PH_CODE_*, proto.h)
//
// - The same tag in the same game process gets the same address back (a restarted payload finds its code there).
// - A new block holds ud2 (0f 0b) until you write it - with fb_code_write: phoned writes it for you (below).
// - near: a rel32 hook site (call/jmp cave from there); 0 when the block is reached through absolute pointers.
// - Code must run at any address: rel32 to game code is fixed up when writing (target - (insn_end)), or absolute.
// - Execute-only memory: never read data from the block (it faults); data goes in the game's writable memory.
// - The jump into it at your hook site: fb_hook_write (below) - phoned writes it, one owner per site.
// Header-only: add -I<FruitBasket>/sdk/runtime to use the submodule directly. Apps have phone_code_alloc (phone.h).
#pragma once
#include <stdint.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/time.h>
#include <sys/select.h>
#include <stddef.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include "proto.h"

static int fb_game_seen_;   // the game process phoned last answered for (fb_game_pid)

// one request to phoned, its CODEACK back (asked again 4 times: UDP); 0 = PH_CODE_OK, else PH_CODE_*
static inline int fb_space_ask_(void *q, size_t qn, struct ph_hdr *h, const char *tag, int wait_s, uint64_t *addr) {
    int st = PH_CODE_NOHOST; *addr = 0;
    int s = socket(AF_INET, SOCK_DGRAM, 0);
    if (s < 0) return st;
    struct sockaddr_in me, host; memset(&me, 0, sizeof me); me.sin_family = AF_INET; me.sin_addr.s_addr = htonl(0x7f000001);
    memset(&host, 0, sizeof host); host.sin_family = AF_INET; host.sin_port = htons(PH_PORT); host.sin_addr.s_addr = htonl(0x7f000001);
    struct timeval tv; gettimeofday(&tv, 0);
    h->ver = PH_VER; h->len = (uint16_t)(qn > 0xffff ? 0xffff : qn); h->token = (uint32_t)(tv.tv_usec ^ tv.tv_sec * 1000003u ^ (uint32_t)getpid() << 16);
    strncpy(h->slug, "fbcode", sizeof h->slug - 1);
    if (!bind(s, (struct sockaddr *)&me, sizeof me))
        for (int tries = 0; tries < 4 && st == PH_CODE_NOHOST; tries++) {   // (UDP: asked again; the answer is the same)
            sendto(s, q, qn, 0, (struct sockaddr *)&host, sizeof host);
            for (;;) {
                fd_set rs; FD_ZERO(&rs); FD_SET(s, &rs); struct timeval w = {wait_s, 300000};
                if (select(s + 1, &rs, 0, 0, &w) <= 0) break;
                union { struct ph_hdr h; struct ph_codeack a; } m; memset(&m, 0, sizeof m);
                ssize_t n = recv(s, &m, sizeof m, 0);
                if (n < (ssize_t)sizeof m.h || m.h.token != h->token) continue;
                if (m.h.type == PH_RESET) { st = PH_CODE_OLDHOST; break; }   // a phoned without code space (0.1)
                if (m.h.type == PH_CODEACK && n >= (ssize_t)PH_CODEACK_V1 && !strncmp(m.a.tag, tag, 31)) {
                    st = m.a.status; *addr = m.a.addr;
                    if (n >= (ssize_t)sizeof m.a) fb_game_seen_ = m.a.game;   // (a phoned before 0.2.0's last build: not said)
                    break; }
            }
        }
    close(s); return st;
}
static inline uint64_t fb_space_alloc_(int type, const char *tag, uint32_t len, uint64_t near, int *status) {
    struct ph_code q; memset(&q, 0, sizeof q); q.h.type = (uint8_t)type;
    strncpy(q.tag, tag, sizeof q.tag - 1); q.len = len; q.near = near; uint64_t at;
    int st = fb_space_ask_(&q, sizeof q, &q.h, q.tag, type == PH_DATA ? 1 : 0, &at);   // (data: the first one waits for the game)
    if (status) *status = st; return st == PH_CODE_OK ? at : 0;
}
static inline uint64_t fb_code_alloc(const char *tag, uint32_t len, uint64_t near, int *status) { return fb_space_alloc_(PH_CODE, tag, len, near, status); }
// Data space: len bytes of writable game memory (16-aligned; zeroed when new) for a payload's caves, out of a block of
// the game's own heap (phoned asks the game once per run: needs its always-on hook, "nc" in phoned/version). Same tag,
// same address for the game's run. Never fixed places in the game's .bss: other mods keep their state there.
static inline uint64_t fb_data_alloc(const char *tag, uint32_t len, int *status) { return fb_space_alloc_(PH_DATA, tag, len, 0, status); }
// Write your code: n bytes at off into the block of tag (from fb_code_alloc, this game process). phoned writes them
// through the game's page tables and reads them back - never write game code yourself (a page-table root kept from an
// earlier game process writes nowhere). Each byte replaced must be ud2 filler, what phoned last wrote there, or the
// same byte; to replace an image after phoned restarted, pass the bytes you wrote before as old (else NULL).
// Longer images go in pieces of PH_CODEW_MAX (half with old): write the body first, the jump into it last.
// Returns PH_CODE_OK or PH_CODE_* (PH_CODE_BUSY: other bytes there - not yours; PH_CODE_NOBLOCK: no block of that tag
// in this game process: fb_code_alloc it first).
static inline int fb_code_write(const char *tag, uint32_t off, const void *bytes, uint32_t n, const void *old) {
    static struct ph_codew q; uint32_t step = old ? PH_CODEW_MAX / 2 : PH_CODEW_MAX; int st = PH_CODE_BAD;
    for (uint32_t done = 0; done < n; done += step) {
        uint32_t k = n - done < step ? n - done : step;
        memset(&q, 0, offsetof(struct ph_codew, data)); q.h.type = PH_CODEW; strncpy(q.tag, tag, sizeof q.tag - 1);
        q.off = off + done; q.n = k; q.flags = old ? PH_CODEW_OLD : 0;
        memcpy(q.data, (const uint8_t *)bytes + done, k); if (old) memcpy(q.data + k, (const uint8_t *)old + done, k);
        uint64_t at; st = fb_space_ask_(&q, offsetof(struct ph_codew, data) + (size_t)k * (old ? 2 : 1), &q.h, q.tag, 0, &at);
        if (st != PH_CODE_OK) break;
    }
    return st;
}
// A few bytes (1..64) of the game's read-only data (a vtable entry, a table) changed by phoned: only where the bytes
// are old now (compare and write; the new ones already there: done). Not code (fb_code_write), not writable data (write
// that yourself). One tag owns a range for the game's run (others get PH_CODE_BUSY); write the original bytes back to
// end your patch. PH_CODE_OK or PH_CODE_* (PH_CODE_RANGE: not in the game's read-only data).
static inline int fb_rodata_write(const char *tag, uint64_t addr, const void *bytes, const void *old, uint32_t n) {
    struct ph_rodataw q; memset(&q, 0, sizeof q); q.h.type = PH_RODATAW; strncpy(q.tag, tag, sizeof q.tag - 1);
    if (!n || n > PH_RODATA_MAX || !bytes || !old) return PH_CODE_BAD;
    q.addr = addr; q.n = n; memcpy(q.data, bytes, n); memcpy(q.old, old, n);
    uint64_t at; return fb_space_ask_(&q, sizeof q, &q.h, q.tag, 0, &at);
}
// Your hook's jump at its site in the game's own code, written by phoned: never write game code yourself (two mods
// can race on a site, and a page-table root kept from an earlier game process writes nowhere). Compare and write: only
// where the bytes there are old now (the new ones already there: done). The n bytes (1..16 in the message, but they
// must sit in one aligned 8-byte word, so at most 8) go in as one 8-byte store: a thread running the site sees the old
// bytes or the new ones, never half a jump - a jump that crosses a word is refused (PH_CODE_BAD). Only the game's code
// (PH_CODE_RANGE), never phoned's own hook sites (PH_CODE_BUSY) or a code-space block (fb_code_write). One tag owns a
// range for the game's run (others get PH_CODE_BUSY); write the original bytes back (new = what old was) to take your
// hook out and give the site up. Another mod's jump already there: pass it as old (chain to its target from your
// block), and put it back as new when you stop. PH_CODE_OK or PH_CODE_* (PH_CODE_OLDHOST: a phoned before 0.2.9).
static inline int fb_hook_write(const char *tag, uint64_t site, const void *bytes, const void *old, uint32_t n) {
    struct ph_hookw q; memset(&q, 0, sizeof q); q.h.type = PH_HOOKW; strncpy(q.tag, tag, sizeof q.tag - 1);
    if (!n || n > PH_HOOKW_MAX || !bytes || !old) return PH_CODE_BAD;
    q.addr = site; q.n = n; memcpy(q.data, bytes, n); memcpy(q.old, old, n);
    uint64_t at; return fb_space_ask_(&q, sizeof q, &q.h, q.tag, 0, &at);
}
// The game process phoned's last answer was for (0: none, or a phoned that doesn't say): a payload that keeps game
// addresses compares it with the one it had (FruitBasket's apps: phone_game_pid, PHONE_EV_GAME)
static inline int fb_game_pid(void) { return fb_game_seen_; }
// The control block's address (proto.h FB_CTL_FILE): the native-call block is at fb_ctl() + FB_NC_*. 0 = a phoned
// that doesn't say (0.2.2 or older: its block is the game's own memory - make no native calls), or none running.
static inline uint64_t fb_ctl(void) {
    char b[64] = {0}; int fd = open(FB_CTL_FILE, O_RDONLY); if (fd < 0) return 0;
    ssize_t n = read(fd, b, sizeof b - 1); close(fd); if (n <= 4 || memcmp(b, "ctl ", 4)) return 0;
    uint64_t a = 0; for (const char *c = b + 4 + (b[4] == '0' && (b[5] == 'x' || b[5] == 'X') ? 2 : 0); ; c++) {
        int d = *c >= '0' && *c <= '9' ? *c - '0' : *c >= 'a' && *c <= 'f' ? *c - 'a' + 10 : *c >= 'A' && *c <= 'F' ? *c - 'A' + 10 : -1;
        if (d < 0) break; a = a << 4 | (uint64_t)d; }
    return a;
}
// ---- native calls through phoned (PH_NATIVE, FruitBasket 0.2.9) ----
// One native call on the game's script thread: phoned queues it with every other app's (and its own), so callers never
// write over each other in the control block. Blocks the calling thread until the result (call it from a worker
// thread, not a loop that must keep running). fn: the native's handler (or your own code: rdi = {args, ret, u32 argc}).
// flags: PH_NATIVE_ANY_TIME (the phone closed too), PH_NATIVE_WAIT(s) (0: 20 s), PH_NATIVE_SCRIPT(id) (ANY_TIME only:
// just that script). ret: the 3 result slots (may be NULL). Returns PH_NATIVE_OK or PH_NATIVE_* (proto.h).
// fb_native_ex: a full 32-bit script id (0: the one in flags), the 16 argument slots after the call (args_out, may be
// NULL: for your own code that writes them), the script it ran on (ran_on), and slug (who asks, for phoned's log).
static inline int fb_native_ex(const char *slug, uint64_t fn, const uint64_t *args, int argc, uint64_t ret[3], unsigned flags,
                               uint32_t script, uint64_t args_out[16], uint32_t *ran_on) {
    if (argc < 0 || argc > 16 || !fn || (argc && !args)) return PH_NATIVE_BAD;
    static volatile uint32_t ids;
    struct ph_native q; memset(&q, 0, sizeof q); q.h.type = PH_NATIVE; q.h.ver = PH_VER; q.h.len = sizeof q;
    struct timeval tv; gettimeofday(&tv, 0);
    q.id = __sync_add_and_fetch(&ids, 1);
    q.h.token = (uint32_t)(tv.tv_usec ^ tv.tv_sec * 1000003u ^ (uint32_t)getpid() << 16 ^ (uint32_t)(uintptr_t)&q ^ q.id * 2654435761u);
    strncpy(q.h.slug, slug && slug[0] ? slug : "fbnative", sizeof q.h.slug - 1);
    q.flags = flags & PH_NATIVE_ANY_TIME; q.script = script ? script : flags >> 16; q.argc = (uint32_t)argc; q.fn = fn;
    unsigned secs = flags >> 8 & 0xff; q.timeout_ms = (secs ? secs : 20) * 1000u;
    if (argc) memcpy(q.args, args, (size_t)argc * 8);
    int s = socket(AF_INET, SOCK_DGRAM, 0), st = PH_NATIVE_NOHOST, heard = 0;   // (its own socket: the answer comes to this thread)
    if (s < 0) return st;
    struct sockaddr_in me, host; memset(&me, 0, sizeof me); me.sin_family = AF_INET; me.sin_addr.s_addr = htonl(0x7f000001);
    memset(&host, 0, sizeof host); host.sin_family = AF_INET; host.sin_port = htons(PH_PORT); host.sin_addr.s_addr = htonl(0x7f000001);
    if (bind(s, (struct sockaddr *)&me, sizeof me)) { close(s); return st; }
    double t0 = tv.tv_sec + tv.tv_usec / 1e6, end = t0 + q.timeout_ms / 1000.0 + 3, next = 0, now = t0;
    for (;;) {
        if (now >= next) { sendto(s, &q, sizeof q, 0, (struct sockaddr *)&host, sizeof host); next = now + 1; }   // (again each second: UDP)
        if (!heard && now - t0 > 3.5) break;    // nothing from phoned: not running
        if (now > end) { st = PH_NATIVE_TIMEOUT; break; }
        double w = (next < end ? next : end) - now; if (w < 0.001) w = 0.001;
        fd_set rs; FD_ZERO(&rs); FD_SET(s, &rs); struct timeval wt = {(long)w, (long)((w - (long)w) * 1e6)};
        if (select(s + 1, &rs, 0, 0, &wt) > 0) {
            union { struct ph_hdr h; struct ph_nativeack a; } m; memset(&m, 0, sizeof m);
            ssize_t n = recv(s, &m, sizeof m, 0);
            if (n >= (ssize_t)sizeof m.h && m.h.token == q.h.token) {
                if (m.h.type == PH_RESET) { st = PH_NATIVE_OLDHOST; break; }   // a phoned before PH_NATIVE
                if (m.h.type == PH_NATIVEACK && n >= (ssize_t)sizeof m.a && m.a.id == q.id) {
                    if (m.a.status == PH_NATIVE_QUEUED) heard = 1;
                    else {
                        st = m.a.status; if (m.a.game) fb_game_seen_ = m.a.game;
                        if (ret) memcpy(ret, m.a.ret, sizeof m.a.ret);
                        if (args_out) memcpy(args_out, m.a.args, sizeof m.a.args);
                        if (ran_on) *ran_on = m.a.script;
                        break; }
                }
            }
        }
        gettimeofday(&tv, 0); now = tv.tv_sec + tv.tv_usec / 1e6;
    }
    close(s); return st;
}
static inline int fb_native(uint64_t fn, const uint64_t *args, int argc, uint64_t ret[3], unsigned flags) {
    return fb_native_ex(NULL, fn, args, argc, ret, flags, 0, NULL, NULL);
}
static inline const char *fb_native_err(int st) {
    switch (st) {
    case PH_NATIVE_OK: return "ok"; case PH_NATIVE_BUSY: return "phoned's queue is full (or an older payload wrote over the call)";
    case PH_NATIVE_TIMEOUT: return "not done in time"; case PH_NATIVE_NOGAME: return "no game (or its hooks aren't in, or it changed)";
    case PH_NATIVE_BAD: return "bad request"; case PH_NATIVE_OLDHOST: return "phoned is older than FruitBasket 0.2.9"; default: return "phoned not running"; }
}
static inline const char *fb_code_err(int st) {
    switch (st) {
    case PH_CODE_OK: return "ok"; case PH_CODE_NOGAME: return "the game isn't running"; case PH_CODE_NOPOOL: return "no space (another game build, or for data: phoned's always-on hook isn't running)";
    case PH_CODE_FULL: return "no room left"; case PH_CODE_FAR: return "out of rel32 reach of the hook site"; case PH_CODE_BAD: return "bad request";
    case PH_CODE_NOBLOCK: return "no block of that tag in this game (allocate it first)"; case PH_CODE_BUSY: return "other bytes there (not filler or yours: pass the old bytes)";
    case PH_CODE_WRITE: return "the write didn't take"; case PH_CODE_RANGE: return "not in the game's read-only data (fb_rodata_write) or code (fb_hook_write)";
    case PH_CODE_OLDHOST: return "phoned is older than FruitBasket 0.2"; default: return "phoned not running"; }
}

// ---- game toasts (PH_CAP_TOAST hosts, FruitBasket 0.2.9): the game's own top-right notification, or its help text box
// (flags PH_TOAST_HELP: title is the text, body unused). phoned answers at once: PH_TOAST_OK (it posts it within a few
// frames), or PH_TOAST_LIMITED / _BUSY / _OFF / _NOGAME / _BAD (proto.h); FB_TOAST_OLDHOST: a phoned without toasts,
// FB_TOAST_NOHOST: no answer. Texts are UTF-8, cut at a whole character before PH_TOASTLEN bytes. duration_ms: 0 = 5 s.
// Doesn't block for long (an answer comes in a millisecond or so; 2.5 s at most when phoned isn't running).
#define FB_TOAST_OLDHOST (-1)
#define FB_TOAST_NOHOST  (-2)
static inline size_t fb_toast_cut(char *dst, const char *src) {   // src into dst[PH_TOASTLEN] at a whole UTF-8 character
    size_t n = 0;
    if (src) while (n < PH_TOASTLEN - 1 && src[n]) n++;
    if (src && src[n]) while (n && ((unsigned char)src[n] & 0xc0) == 0x80) n--;   // (cut inside a character: before it)
    if (n) memcpy(dst, src, n);
    memset(dst + n, 0, PH_TOASTLEN - n); return n;
}
static inline int fb_toast_ex(const char *slug, unsigned flags, const char *title, const char *body, unsigned duration_ms) {
    static volatile uint32_t ids;
    struct ph_toast q; memset(&q, 0, sizeof q); q.h.type = PH_TOAST; q.h.ver = PH_VER; q.h.len = sizeof q;
    struct timeval tv; gettimeofday(&tv, 0);
    q.id = __sync_add_and_fetch(&ids, 1);
    q.h.token = (uint32_t)(tv.tv_usec ^ tv.tv_sec * 1000003u ^ (uint32_t)getpid() << 16 ^ (uint32_t)(uintptr_t)&q ^ q.id * 2654435761u);
    strncpy(q.h.slug, slug && slug[0] ? slug : "fbtoast", sizeof q.h.slug - 1);
    q.flags = flags & PH_TOAST_HELP; q.duration_ms = duration_ms;
    fb_toast_cut(q.text[0], title); fb_toast_cut(q.text[1], flags & PH_TOAST_HELP ? NULL : body);
    int s = socket(AF_INET, SOCK_DGRAM, 0), st = FB_TOAST_NOHOST;
    if (s < 0) return st;
    struct sockaddr_in me, host; memset(&me, 0, sizeof me); me.sin_family = AF_INET; me.sin_addr.s_addr = htonl(0x7f000001);
    memset(&host, 0, sizeof host); host.sin_family = AF_INET; host.sin_port = htons(PH_PORT); host.sin_addr.s_addr = htonl(0x7f000001);
    if (!bind(s, (struct sockaddr *)&me, sizeof me))
        for (int tries = 0; tries < 3 && st == FB_TOAST_NOHOST; tries++) {   // (UDP: asked again; the same id is one toast)
            sendto(s, &q, sizeof q, 0, (struct sockaddr *)&host, sizeof host);
            for (;;) {
                fd_set rs; FD_ZERO(&rs); FD_SET(s, &rs); struct timeval w = {0, 800000};
                if (select(s + 1, &rs, 0, 0, &w) <= 0) break;
                union { struct ph_hdr h; struct ph_toastack a; } m; memset(&m, 0, sizeof m);
                ssize_t n = recv(s, &m, sizeof m, 0);
                if (n < (ssize_t)sizeof m.h || m.h.token != q.h.token) continue;
                if (m.h.type == PH_RESET) { st = FB_TOAST_OLDHOST; break; }   // a phoned before toasts
                if (m.h.type == PH_TOASTACK && n >= (ssize_t)sizeof m.a && m.a.id == q.id) { st = m.a.status; if (m.a.game) fb_game_seen_ = m.a.game; break; }
            }
        }
    close(s); return st;
}
static inline int fb_toast(const char *title, const char *body) { return fb_toast_ex(NULL, 0, title, body, 0); }
static inline int fb_help_text(const char *text) { return fb_toast_ex(NULL, PH_TOAST_HELP, text, NULL, 0); }
static inline const char *fb_toast_err(int st) {
    switch (st) {
    case PH_TOAST_OK: return "ok"; case PH_TOAST_LIMITED: return "one per 2 seconds"; case PH_TOAST_BUSY: return "another one is on its way";
    case PH_TOAST_OFF: return "game toasts are off in phoned (or for this game build)"; case PH_TOAST_NOGAME: return "no game, or its hooks aren't in";
    case PH_TOAST_BAD: return "no text"; case FB_TOAST_OLDHOST: return "phoned is older than FruitBasket 0.2.9"; default: return "phoned not running"; }
}
