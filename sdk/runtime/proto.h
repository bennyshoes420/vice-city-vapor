// proto.h - phone host (phoned) <-> app payload messages: UDP on 127.0.0.1, little endian, one message per datagram.
// An app registers (REG + its screen file in SCR chunks), then sends values (INT, TEXT) and a PING every second; the
// host answers every REG/PING with an ACK and sends EVENTs. An app the host has not heard from for PH_TIMEOUT seconds
// (or that sent BYE) is removed. A RESET asks the app to register again (e.g. the host restarted).
#pragma once
#include <stdint.h>
#include <stddef.h>

#define FB_VERSION  "0.2.9"
#define FB_SDK_VERSION "0.2.9"
#ifndef FB_ROOT
#define FB_ROOT     "/data/fruitbasket"
#endif
// FB_ROOT on the console: phoned/ (the host's log + triggers), apps/<slug>/
#define FB_APPS     FB_ROOT "/apps"
#ifndef PH_PORT
#define PH_PORT     9120       // (tests use another)
#endif
#define PH_VER      3
#define PH_TIMEOUT  4.0
#define PH_MAXAPPS  8
#define PH_MAXEV    32         // events in the registration's first list (every host)
#define PH_MAXEV_ALL 0x60      // with its extension (PH_CAP_EXT hosts): 96, app events are < 0x60 (PH_EV_LEFT | i below 0xE0)
#define PH_CHUNK    4096
#define PH_INTS     7          // per app: 0..2 in its models (with the grid focus flag), 3 in PhoneNav (ui.NAV2), 4..6 in
                                // PhoneExt / PhoneExt2 (PH_CAP_EXT hosts; host slots 11..13: slot 10 is the page again)
#define PH_TEXTS    10         // per app: 0..2 in the app models (the host's has one more: the focused app's name),
                                // 3 in the card UI model's spare subheader (host slot 7; the card uses 4..6), 4..5 in PhoneNav (8, 9),
                                // 6..9 in PhoneExt / PhoneExt2 (PH_CAP_EXT hosts; host slots 10..13)
#define PH_TEXTLEN  0x200      // with the NUL; a text of 0x80 bytes or more goes to the game alone (host: TXT)
#define PH_MAXPICS  24         // pictures per app (picture.py): BC7 pixels the host paints into borrowed game textures
#define PH_PICMAX   (256 * 1024)
#define PH_I_CARD_HOTKEY 0x40  // INT message index: v = 1: Triangle on the home screen opens this (the card) app
#define PH_I_CARD_SHOW   0x41  // INT message index: v = 0: the app's home screen card (App(card=True)) is hidden
#define PH_I_PAGE        0x42  // INT message index: v = the page to show (single-screen apps, while on screen; PH_CAP_EXT hosts)
#define PH_EV_LEFT  0x80       // | i: app event i from Left (ui.adjustable rows; Right / Cross send i); app events < 0x60
#define PH_EV_PAGE  0xE0       // + n: page n of the app was put on screen (host -> app event)
#define PH_EV_CARD  0xF0       // the card's transport buttons: + 0 prev, 1 play/pause, 2 next (events of the card app)
#define PH_EV_SHOWN  0xF4      // the app's screen came on the phone (PH_CAP_SHOWN hosts; ph_ack.shown says it too)
#define PH_EV_HIDDEN 0xF5      // it went away: the app left (home screen, another app), the game's phone gone
#define PH_MAXPAGES 8          // screens per app (pages: tabs, About); the screen file is their concatenation
#define PH_VPAGES   16         // pages of a single-screen app (panels of one screen; PH_CAP_EXT hosts, else 8)
#define PH_CAP_TOAST       0x4000 // PH_TOAST: the game's own toasts and help text (FruitBasket 0.2.9; off until console-tested)
#define PH_CAP_OPTIONS     0x2000 // host accepted Options capture for this app
#define PH_CAP_ROWS        0x1000 // PH_ROW / PH_ROWS: list rows (ui.list_view) on the host's row models (FruitBasket 0.2.9)
#define PH_CAP_HOOKW        0x400 // PH_HOOKW: phoned writes a payload's jump at its hook site in the game's code (0.2.9)
#define PH_CAP_NATIVE       0x200 // PH_NATIVE: native calls through phoned's queue (FruitBasket 0.2.9)
#define PH_CAP_AUDIO        0x100 // audiod ready
#define PH_CAP_PAD          128 // held buttons on this app's live page
#define PH_CAP_LIVE_VISIBLE 64  // the opted-in page is in front now
#define PH_CAP_LIVE_PAGE    32  // the host accepted the app's live page
#define PH_CAP_COMMIT_64K 16   // PH_COMMIT accepts 256 x 256 BC7 frames and PH_PIC_TEMP
#define PH_CAP_COMMIT 8        // ph_ack.caps: PH_PIC_SYNC frames and app ints together (PH_COMMIT)
#define PH_CAP_LIVE 4          // ph_ack.caps: PH_PIC_LIVE frames shown tear-free at up to 30 fps (FruitBasket 0.2.4)
#define PH_CAP_SHOWN 2         // ph_ack.caps: PH_EV_SHOWN / PH_EV_HIDDEN and ph_ack.shown (FruitBasket 0.2.4)
#define PH_CAP_EXT  1          // ph_ack.caps: PH_INTS / PH_TEXTS / PH_MAXEV_ALL / PH_VPAGES / PH_I_PAGE as above (FruitBasket 0.2)

// The control block phoned shares with its game hooks (ctl.inc) holds the native-call (NC) block. Deprecated for apps:
// send PH_NATIVE instead (below; phone_native, fbcode.h fb_native), and phoned writes the block for you. Payloads that
// still write it themselves (PedSwitcher 0.1.5) keep working for one more release: phoned only writes it while NCREQ is
// 0 or 3. Its address is in FB_CTL_FILE ("ctl <hex address> <hex layout>\n", written at phoned start): read it with
// fb_ctl() (fbcode.h) - never a fixed address. FruitBasket 0.2.2 and older had it at 0xE7C2000, which is the game's own
// memory (issue #8); such a phoned writes no FB_CTL_FILE, so fb_ctl() is 0 there: make no native calls then.
#define FB_CTL_FILE  FB_ROOT "/phoned/ctl"
// The game addresses phoned checked for the running game (sdk/game/<version>.txt): "game <pid> <version>" then a line
// "NAME 0x<address>" per entry that matched. Read it with fbgame.h fb_sym / phone_sym, not yourself.
#define FB_SYMS_FILE FB_ROOT "/phoned/syms"
#define FB_NC_ARGS   0x650     // 16 x u64 arguments
#define FB_NC_REQ    0xe40     // u32: 1 = call on the script thread (phone open), 4 = call with the phone closed too
                               // (on the script NC_SID names, 0 any); phoned: 2 busy, 3 done (results in NC_RET)
#define FB_NC_ARGC   0xe44     // u32
#define FB_NC_FN     0xe48     // u64 the native's handler (or your code: rdi = its context {args, ret, u32 argc})
#define FB_NC_RET    0xe50     // 3 x u64
#define FB_NC_SID    0xe68     // u32 NCREQ 4 only on this script id (0: any)
#define FB_NC_WHO    0xe6c     // u32 the script id the last NCREQ 4 call ran on
#define FB_NC_VIA    0xe70     // u32 2 = the always-on hook ran the last call (clear it before NCREQ)
#define FB_NC_BEAT   0xe74     // u32 +1 per pass through the always-on hook
#define FB_NC_SEEN   0xe78     // 8 x u32 recent script ids (slot id & 7)
#define FB_NC_DONE   0xed8     // u32 +1 per call done (by either cave)

enum { PH_REG = 1, PH_SCR, PH_INT, PH_TEXT, PH_PING, PH_BYE, PH_PIC, PH_CODE, PH_DATA, PH_CODEW, PH_RODATAW, PH_COMMIT,   // app -> host
       PH_NATIVE,
       PH_HOOKW = 15,   // (its own number: 14 is left for the next app message)
       PH_ACK = 16, PH_EVENT, PH_RESET, PH_CODEACK, PH_PAD, PH_NATIVEACK };   // host -> app

struct ph_hdr { uint8_t type, ver; uint16_t len; uint32_t token; char slug[24]; };   // token: this run of the app
struct ph_reg { struct ph_hdr h; char name[48]; uint8_t glyph, nev, card, card_art; uint32_t screen_size; uint32_t ev[PH_MAXEV];
                uint8_t npics, pad[3]; uint32_t build; uint64_t pic_key[PH_MAXPICS]; uint32_t pic_size[PH_MAXPICS]; uint16_t pic_w[PH_MAXPICS], pic_h[PH_MAXPICS]; uint8_t pic_fmt[PH_MAXPICS];
                uint8_t npages, tabs, flags, live_page; uint32_t page_size[PH_MAXPAGES];   // tabs: L1 / R1 cycle pages 0..tabs-1 (App tab_hotkey; 0: none)
                uint8_t nev_ext, pad3[3]; uint32_t ev_ext[PH_MAXEV_ALL - PH_MAXEV];   // events 32..: appended (an older host reads the part before)
                char version[16]; };   // the app's version (layout.py; FruitBasket's Installed: phoned/apps), appended after the events
#define PH_REG_V3 offsetof(struct ph_reg, nev_ext)   // the registration without the extension (older clients)
// build: a hash of the app's default screen (its variants share it; 0 = not tracked). The game keeps the first
// screen of a name it showed for the session: a different build of it later made the game exit (0x8b)
#define PH_REG_SINGLE 1        // flags: one screen; its pages are panels shown by the host's page value (int 8, PhoneNav)
#define PH_REG_TAGGED 2        // flags: each build's screens have their own root name (phonekit root_tag): the game takes a new build mid-session
#define PH_REG_LIVE_PAGE 0x04  // slot 0 is a 256x256 BC7 picture while live_page is visible
#define PH_REG_ICON      0x10  // last picture is the static home icon, pad[0] its fallback glyph
#define PH_REG_OPTIONS   0x80  // capture Options on the live pad page
#define PH_REG_LIVE_PAD  0x08  // also send controller samples on that page
// pictures: key = the texture's 64-bit key, w x h, fmt (0x62 BC7) and size of the encoded pixels; sent in PIC chunks
// card: 1 = the app wants the home-screen card (it shows its text 0, text 1, int 0 of int 1), | 2 = with transport buttons
// (play/pause shows bit 0 of int 2 as playing; they arrive as events PH_EV_CARD + 0 prev, 1 play/pause, 2 next);
// card_art: GLYPHS index + 1 (0 = glyph)
struct ph_scr { struct ph_hdr h; uint32_t off, n; uint8_t data[PH_CHUNK]; };
struct ph_int { struct ph_hdr h; uint8_t i, pad[3]; int32_t v; };
struct ph_text { struct ph_hdr h; uint8_t i, pad[3]; char s[PH_TEXTLEN]; };
struct ph_pic { struct ph_hdr h; uint8_t idx, gen, flags, pad; uint32_t off, n; uint8_t data[PH_CHUNK]; };   // gen: 0 = the registered image, 1.. = phone_picture()'s
#define PH_PIC_LIVE 1          // ph_pic.flags: a frame of moving pictures (phone_frame; PH_CAP_LIVE hosts, older ones paint it as phone_picture)
#define PH_PIC_SYNC 2          // keep this generation staged until a commit names it
#define PH_PIC_TEMP 4          // no registered still: return the texture to its other user when hidden
#define PH_SYNC_MAX 4
#define PH_SYNC_SIZE 65536
// One snapshot per changed tick. gen[i] = 0 for pictures outside the group. Repeat unchanged generations too:
// a lost commit, or the next tick changing only an int, mustn't let the ints get ahead of the pictures.
struct ph_commit { struct ph_hdr h; uint32_t seq; int32_t iv[PH_INTS]; uint8_t gen[PH_MAXPICS]; };

// Each receipt bit covers one complete chunk. The last chunk may be shorter.
static inline int ph_pic_chunk_valid(const struct ph_pic *chunk, size_t received, uint32_t picture_size) {
    const size_t header = offsetof(struct ph_pic, data);
    if (received < header || chunk->off >= picture_size || chunk->off % PH_CHUNK) return 0;
    const uint32_t remaining = picture_size - chunk->off;
    const uint32_t expected = remaining < PH_CHUNK ? remaining : PH_CHUNK;
    return chunk->n == expected && received - header >= expected;
}
struct ph_ack { struct ph_hdr h; uint32_t app_id; uint8_t have_screen, live, focused, open; uint32_t pics;   // pics: bit i = picture i arrived
                uint32_t caps;      // PH_CAP_*: appended (an older host's ack ends before it: caps 0)
                int32_t game;       // the game's process id, 0: none (appended in 0.2.0; phone_game_pid, PHONE_EV_GAME)
                uint8_t shown, pad2[3]; };   // 1: the app's screen is on the phone (appended in 0.2.4, PH_CAP_SHOWN)
#define PH_ACK_V3 offsetof(struct ph_ack, caps)
#define PH_ACK_V4 offsetof(struct ph_ack, game)   // an ack with caps, without the game
#define PH_ACK_V5 offsetof(struct ph_ack, shown)  // an ack with the game, without shown (0.2.0 .. 0.2.3)
struct ph_pad { struct ph_hdr h; uint32_t sequence; uint16_t held; uint8_t active, pad; };
struct ph_event { struct ph_hdr h; uint8_t ev, pad[3]; };
#define PH_EV_ROW       0x60   // list rows (PH_CAP_ROWS hosts, only to apps that sent PH_ROWS): Cross on row pad[0]
#define PH_EV_ROW_FOCUS 0x61   // row pad[0] got the selector

// List rows (PH_CAP_ROWS): one list per app (ui.list_view), up to PH_ROWS_MAX rows. The host keeps the latest of each
// row per app and writes the shown app's into its row models (PhoneRow0.., PhoneList). Resend now and then (UDP); the
// same values again change nothing. ROWS: how many rows show (the rest are hidden) and a selector move (focus_seq
// changed: move it to row focus). Sent once the ack has PH_CAP_ROWS; an older host ignores both.
#define PH_ROWS_MAX 32
#define PH_ROWTEXT  256        // a row's title / second line with the NUL (longer: cut)
enum { PH_ROW = 32, PH_ROWS };   // app -> host (outside the enum above: room for its own new types)
struct ph_row { struct ph_hdr h; uint8_t list, row, pad[2]; int32_t icon, value; char text[2][PH_ROWTEXT]; };   // icon: 0 none, i: icons[i - 1]
struct ph_rows { struct ph_hdr h; uint8_t list, pad[3]; uint32_t count; int32_t focus; uint32_t focus_seq; };

// TOAST (PH_CAP_TOAST hosts; any payload, no registration): the game's own notification at the top right (title and
// body), or with PH_TOAST_HELP its help text box at the top left (text[0]). TOASTACK answers at once (h.token and id
// echoed): PH_TOAST_OK = phoned has it and posts it within a few frames (or drops it if the game isn't in play within
// 5 s; phoned.log says which). One at a time and one per 2 s across every app (PH_TOAST_BUSY / _LIMITED). UTF-8, cut at
// PH_TOASTLEN - 1 bytes. duration_ms: 0 = 5 s, at most 30 s. Send it again after a second without an answer (UDP).
enum { PH_TOAST = 34, PH_TOASTACK };   // app -> host, host -> app (after PH_ROW / PH_ROWS)
#define PH_TOAST_HELP 1        // ph_toast.flags: the help text box instead of a toast
#define PH_TOASTLEN 256        // each text with the NUL
struct ph_toast { struct ph_hdr h; uint32_t id, flags, duration_ms, pad; char text[2][PH_TOASTLEN]; };   // title, body (help: text[0])
struct ph_toastack { struct ph_hdr h; uint32_t id; int32_t status; int32_t game, pad; };
enum { PH_TOAST_OK = 0, PH_TOAST_LIMITED, PH_TOAST_BUSY,   // taken / one per 2 s / another one is on its way
       PH_TOAST_OFF, PH_TOAST_NOGAME, PH_TOAST_BAD };      // off on this host (or for this game) / no game, or its hooks aren't in / no text

// Code space in the game for any payload (FruitBasket 0.2; fbcode.h): CODE asks for len bytes of executable game memory
// by tag; CODEACK answers (no registration needed, h.token echoed). The same tag in the same game process gets the same
// block back (len up to the block's). A new block is filled with ud2 (0f 0b) until its owner writes it. near != 0: every
// byte of the block is in rel32 reach of near (a hook site). The blocks last until the game closes.
// DATA (same message, near unused): len bytes of writable game memory (16-aligned, zeroed when new), out of a block of
// the game's own heap phoned gets once per game process; same tag, same block, until the game closes.
struct ph_code { struct ph_hdr h; char tag[32]; uint32_t len, pad; uint64_t near; };
struct ph_codeack { struct ph_hdr h; char tag[32]; uint64_t addr; uint32_t len; int32_t status;
                    int32_t game, pad; };   // the game process the answer is for (appended in 0.2.0: fbcode.h's *game)
#define PH_CODEACK_V1 offsetof(struct ph_codeack, game)
// CODEW: phoned writes n bytes at off into the block of tag (this game process's, from CODE), through the game's page
// tables (the protection isn't changed), and reads them back. Each byte replaced must be the block's ud2 filler, the
// byte phoned last wrote there for this game, the new byte itself, or (flags PH_CODEW_OLD: n old bytes follow the new
// ones) the old byte given. CODEACK answers: addr = the block's start, len = n. One message: up to PH_CODEW_MAX bytes
// (half with old bytes); fbcode.h's fb_code_write sends a longer one in pieces.
#define PH_CODEW_OLD 1
#define PH_CODEW_MAX PH_CHUNK
struct ph_codew { struct ph_hdr h; char tag[32]; uint32_t off, n, flags, pad; uint8_t data[PH_CODEW_MAX]; };
// RODATAW: phoned writes n (1..64) bytes at addr in the game's read-only data (the eboot's .rodata and its
// read-only-after-load data: vtables, tables; never code), if the bytes there now are old (compare and write) - the
// same bytes are taken as done. A range another tag has patched this game is refused (PH_CODE_BUSY), and writing the
// original bytes back ends a patch. CODEACK answers (addr, len = n). Patches last until the game closes.
#define PH_RODATA_MAX 64
struct ph_rodataw { struct ph_hdr h; char tag[32]; uint64_t addr; uint32_t n, pad; uint8_t data[PH_RODATA_MAX], old[PH_RODATA_MAX]; };
// HOOKW (PH_CAP_HOOKW hosts): phoned writes n (1..16) bytes at a hook site in the game's own code (the eboot's text),
// for a payload's jump into its block: compare and write (only if the bytes there now are old; new already there:
// done). The bytes must sit in one aligned 8-byte word (phoned writes that word in one store, so a thread running the
// site never sees half a jump): else PH_CODE_BAD - so at most 8 bytes for now (the message has room for 16). Never phoned's own hook sites (PH_CODE_BUSY) or a code-space block
// (PH_CODE_RANGE: fb_code_write). One tag owns a range for the game's run (others: PH_CODE_BUSY); writing the original
// bytes back ends it. CODEACK answers (addr, len = n).
#define PH_HOOKW_MAX 16
struct ph_hookw { struct ph_hdr h; char tag[32]; uint64_t addr; uint32_t n, pad; uint8_t data[PH_HOOKW_MAX], old[PH_HOOKW_MAX]; };
enum { PH_CODE_OK = 0, PH_CODE_NOGAME, PH_CODE_NOPOOL, PH_CODE_FULL, PH_CODE_FAR, PH_CODE_BAD,
       PH_CODE_NOBLOCK, PH_CODE_BUSY, PH_CODE_WRITE,   // CODEW: no such block in this game (or past its end) / bytes there not
                                                       // filler, ours or old / the write or its read-back failed
       PH_CODE_RANGE,   // RODATAW: not (all) in the game's read-only data; HOOKW: not in the game's code
       PH_CODE_NOHOST = -1, PH_CODE_OLDHOST = -2 };   // (the last two: fbcode.h's, no answer / a host without it)

// NATIVE (PH_CAP_NATIVE hosts; any payload, no registration): one native call, run by phoned on the game's script
// thread. phoned queues the calls of every app and its own, writes the NC block for one at a time and answers with
// NATIVEACK (h.token and id echoed): first PH_NATIVE_QUEUED (it has it; asked again, the same), then the result. Send
// it again every second until the result comes (UDP): the same token + id is one call, run once. timeout_ms (0: 20 s,
// at most 120 s) counts from phoned's first copy: queued, then written; a call not taken by then is withdrawn, one
// taken and not done answers PH_NATIVE_TIMEOUT. fn: a native's handler, or your own code (rdi = {args, ret, u32 argc}).
// flags PH_NATIVE_ANY_TIME: on any script (or only script, if not 0) through the always-on hook, the phone closed too
// (NCREQ 4); without: on the phone's script, only while the phone is out (NCREQ 1).
#define PH_NATIVE_ANY_TIME 1
#define PH_NATIVE_WAIT(s)   (((unsigned)(s) & 0xff) << 8)      // fb_native / phone_native flags: seconds (0: 20)
#define PH_NATIVE_SCRIPT(id) (((unsigned)(id) & 0xffff) << 16) // ... and with ANY_TIME only on this script id (0: any)
struct ph_native { struct ph_hdr h; uint32_t id, flags, script, argc, timeout_ms, pad; uint64_t fn; uint64_t args[16]; };
struct ph_nativeack { struct ph_hdr h; uint32_t id; int32_t status; int32_t game;   // the game process it ran in
                      uint32_t script;    // NCREQ 4: the script id it ran on
                      uint64_t ret[3]; uint64_t args[16]; };   // the result slots, and the argument slots after the call
enum { PH_NATIVE_OK = 0, PH_NATIVE_BUSY,   // phoned's queue is full, or an older payload wrote over the block
       PH_NATIVE_TIMEOUT, PH_NATIVE_NOGAME,   // not done in time / no game (or its hooks aren't in), or it changed mid-call
       PH_NATIVE_BAD, PH_NATIVE_OLDHOST, PH_NATIVE_NOHOST,   // bad request / (fbcode.h's:) a phoned without it, no answer
       PH_NATIVE_QUEUED = 0x100 };   // (NATIVEACK only: phoned has it, the result follows)
