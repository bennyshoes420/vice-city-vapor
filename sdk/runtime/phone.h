// phone.h - FruitBasket (GTA VI phone apps): the API for an app's C code (app.c).
//
// An app is its own payload: app.c + the client (client.c), which registers the app with the phone host (phoned, the
// resident payload that hooks the game) over UDP on 127.0.0.1 (proto.h). The host puts the app on the phone's home grid
// at the next phone open, shows its screen while its entry is opened and forwards its button events here. Start and stop
// apps at any time (several at once); a stopped app leaves the grid at the next phone open.
//
// Values the screen can show (bind them in layout.py with ui.INT(i) / ui.TEXT(i)):
//   ints  0..2, 4..6  (int32)                 e.g. a progress value, a 0/1 flag for an icon's alpha or visibility
//   texts 0..9  (UTF-8, up to 511 bytes)       e.g. labels, or a list ("~n~" between lines); longer text is cut at a
//                                             character boundary (text 3: the card's, short)
//   ints 4..6 and texts 6..9 need FruitBasket 0.2 (the build adds that requirement when the layout binds them)
// Set them any time (also before the host is running): the client keeps the latest values and sends them.
// (The models are shared by all apps: the host shows the values of the app whose grid entry has focus.)
#pragma once
#include <stdint.h>
#include <stddef.h>

// ---- implemented by the app ----
void app_init(void);             // once, when the payload starts (the host or the game may not be running yet)
void app_tick(double now);       // ~10 times a second (PHONE_TICK_S, client.c)
void app_event(int ev);          // a button posted one of the app's events (EV_* in app_gen.h, from layout.py), or with
                                 // App(card_controls=True) one of the card's buttons: PHONE_EV_CARD_PREV / _PLAYPAUSE / _NEXT
enum { PHONE_EV_CARD_PREV = 0xF0, PHONE_EV_CARD_PLAYPAUSE, PHONE_EV_CARD_NEXT };   // (= PH_EV_CARD + 0..2)
#define PHONE_EV_GAME 0xF8             // event: the game's process changed (closed, or a new one: phone_game_pid()) - drop
                                       // whatever you kept of the old one (addresses, page tables, your hooks' state)
#define PHONE_EV_SHOWN  0xF4           // event: the app's screen came on the phone (phone_shown(); FruitBasket 0.2.4 hosts)
#define PHONE_EV_HIDDEN 0xF5           // event: it went away (home screen, another app, the game's phone gone): stop live work
#define PHONE_EV_PAGE(n) (0xE0 + (n))
#define PHONE_EV_LEFT 0x80             // ev = PHONE_EV_LEFT | i: Left on an adjustable row (ui.adjustable) of event i;
#define PHONE_EV_IS_LEFT(ev) ((ev) >= 0x80 && (ev) < 0xE0)   // Right / Cross give plain i   // event: page n (0 = the first screen) was put on screen (e.g. fill its list)

// ---- provided by the client ----
#define PHONE_INTS  7
#define PHONE_TEXTS 10
void phone_int(int i, int32_t v);          // set int i (0..6; 3 = ui.NAV2)
void phone_text(int i, const char *utf8);  // set text i (0..9), up to 511 bytes ("~n~" = line break)
void phone_page(int n);                    // single-screen apps: show page n (its index: page 0, then the others in
                                           // number order, as PHONE_EV_PAGE counts) while the app is on screen; the
                                           // app gets PHONE_EV_PAGE(n) as for any page change. FruitBasket 0.2 (older: ignored)
uint32_t phone_host_caps(void);            // the host's PH_CAP_* (proto.h): PH_CAP_EXT = FruitBasket 0.2's limits; 0 = older
// One stream per app. Combine outputs with one visibility policy. See docs/apps.md.
#define PHONE_AUDIO_TV          0x01
#define PHONE_AUDIO_PAD         0x02
#define PHONE_AUDIO_APP_SHOWN   0x00
#define PHONE_AUDIO_PHONE_SHOWN 0x04
#define PHONE_AUDIO_BACKGROUND  0x08
int phone_audio_open(unsigned flags);  // positive handle, -1 if unavailable or invalid
int phone_audio_write(int h, const int16_t *pcm, unsigned frames); // 48 kHz stereo, up to 512 frames accepted
int phone_audio_pause(int h, int paused); // 0 on success, -1 on error
int phone_audio_close(int h);
int phone_open_url(const char *url);      // the PS5's web browser on url (the game keeps running behind it); 0: ok
int phone_picture(int i, const void *bc7, uint32_t size);   // replace picture i (a layout.py slot: PIC_<NAME>) with these
                                           // pixels (BC7, its exact size). -1: bad size
                                           // NULL restores the built-in image for static slots. For a live slot it
                                           // discards the queued frame. The host restores its image when the page ends.
int phone_live_picture_supported(void);     // host accepted this app's PHONE_LIVE_PAGE registration
int phone_live_picture_visible(void);       // the host tracks its live picture page as foreground
int phone_pad_state(uint16_t *held, uint16_t *pressed); // fresh foreground DualSense sample, 0 when unavailable
enum phone_pad_button {
    PHONE_PAD_L3 = 0x0002, PHONE_PAD_R3 = 0x0004, PHONE_PAD_OPTIONS = 0x0008,
    PHONE_PAD_UP = 0x0010, PHONE_PAD_RIGHT = 0x0020, PHONE_PAD_DOWN = 0x0040, PHONE_PAD_LEFT = 0x0080,
    PHONE_PAD_L2 = 0x0100, PHONE_PAD_R2 = 0x0200, PHONE_PAD_L1 = 0x0400, PHONE_PAD_R1 = 0x0800,
    PHONE_PAD_TRIANGLE = 0x1000, PHONE_PAD_CIRCLE = 0x2000, PHONE_PAD_CROSS = 0x4000, PHONE_PAD_SQUARE = 0x8000,
};
int phone_frame(int i, const void *bc7, uint32_t size);     // moving pictures: one frame for picture i, shown at once
                                           // (up to 30 fps, buffered when available). Call only while shown.
                                           // Older hosts (phone_host_caps() without PH_CAP_LIVE) paint about 2 a second
void phone_sync_frames(uint32_t mask);     // call before phone_frame in app_tick: present these slots (bit i, up to 4
                                           // of 16 KB each, 64 KB with PH_CAP_COMMIT_64K) with this tick's ints
                                           // while shown. Older hosts ignore it. Slots with no built-in picture
                                           // need PH_CAP_COMMIT_64K and accept only these synchronized frames.
void phone_card_hotkey(int on);            // card app: 1 = Triangle on the home screen opens it (prompt: its name)
void phone_card_show(int on);              // card app: 0 = its card is hidden from the home screen (default 1)
int phone_live(void);                      // 1 while the host has the app and the game's phone is ready for it
int phone_focused(void);                   // 1 while the app's grid entry has focus on the home screen
int phone_shown(void);                     // 1 while the app's screen is on the phone, 0 not; -1: the host can't say (before 0.2.4)
double phone_now(void);                    // seconds (wall clock, sub-second resolution)
int phone_repeat(void);                    // in app_event(): how many times the same event (and direction) came just
                                           // before this one, each within PHONE_REPEAT_S (0.35 s): 0 = a fresh press,
                                           // rising while the button is held or tapped fast. Fine steps at 0, coarse later
int phone_notify(const char *message);   // PS5 popup. 0 submitted, -2 rate limited (one per 3 seconds), other errors nonzero
// The game's own notifications (FruitBasket 0.2.9 hosts with PH_CAP_TOAST; players can turn them off: phoned/no_toasts): a toast at the top
// right (title and body, ~5 s) or the help text box at the top left. One per 2 seconds across every app. UTF-8, up to
// 255 bytes each (cut at a character). Returns once phoned answers (a few ms; ~2.4 s when it's gone: call it off
// the main loop if that matters): 0 = phoned has it and shows it within a few frames (or drops it
// when the game isn't in play within 5 s), else PHONE_TOAST_*.
#define PHONE_TOAST_LIMITED (-2)   // one per 2 seconds (every app together)
#define PHONE_TOAST_BUSY    (-3)   // another app's is on its way
#define PHONE_TOAST_OFF     (-4)   // this FruitBasket doesn't show game toasts (older, turned off, or another game build)
#define PHONE_TOAST_NOGAME  (-5)   // no game, or its hooks aren't in
#define PHONE_TOAST_BAD     (-6)   // no text
#define PHONE_TOAST_NOHOST  (-7)   // phoned didn't answer
int phone_toast(const char *title, const char *body);   // the game's top-right toast (either text may be empty, not both)
int phone_help_text(const char *text);     // the game's help text box (top left)
int phone_toasts_supported(void);          // 1: the host shows game toasts now (PH_CAP_TOAST)
void phone_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));   // -> <dir>/<slug>.log
const char *phone_dir(void);               // /data/fruitbasket/apps/<slug>: the app's files, log + triggers

// Settings (any thread): loaded on first use, saved half a second after the last change. Set and save return 0 or -1.
int phone_pref_int(const char *key, int fallback);
void phone_pref_text(const char *key, char *buf, size_t n, const char *fallback);
int phone_pref_set_int(const char *key, int value);
int phone_pref_set_text(const char *key, const char *value);
int phone_pref_save(void);                 // write pending changes now

void phone_require(int i, int met);        // requirement i of App(requires=...) is there (1) or missing (0): while one
                                           // is missing (for 3 s) the app shows its "Needs" screen; unreported = met
int phone_needs(void);                     // 1 while the Needs screen is up
void phone_variant(int v);                 // with @app.variant: 1 = register the variant screens (e.g. a dark theme),
                                           // 0 = the app's own; applied once the app has been left (2 s without focus)
uint64_t phone_code_alloc(const char *tag, uint32_t len, uint64_t near);   // executable space in the game for the app's
                                           // own hooks (fbcode.h: rules, PH_CODE_* in phone_code_status()); 0: none. FruitBasket 0.2
uint64_t phone_data_alloc(const char *tag, uint32_t len);   // writable game memory for the app's caves' data (fbcode.h); 0: none
int phone_code_write(const char *tag, uint32_t off, const void *bytes, uint32_t n, const void *old);   // your code into
                                           // your block (phoned writes it: fbcode.h fb_code_write); PH_CODE_OK or PH_CODE_*
int phone_rodata_write(const char *tag, uint64_t addr, const void *bytes, const void *old, uint32_t n);   // 1..64 bytes
                                           // of the game's read-only data (a vtable entry), by phoned, if they're old now
                                           // (fbcode.h fb_rodata_write); PH_CODE_OK or PH_CODE_*
int phone_hook_write(const char *tag, uint64_t site, const void *bytes, const void *old, uint32_t n);   // your hook's
                                           // jump at its site in the game's code, by phoned, if the bytes there are old
                                           // (fbcode.h fb_hook_write: one aligned 8-byte word); PH_CODE_OK or PH_CODE_*
int phone_code_status(void);               // the last phone_code_alloc's / _write's / phone_data_alloc's PH_CODE_* (proto.h)
int phone_game_pid(void);                  // the game's process id (0: none; from the host, ~1 s), PHONE_EV_GAME when it changes
int phone_trigger(const char *name);       // <dir>/<name> exists: delete it and return 1 (handy for tests)

// ---- the game's memory (fbgame.h). Safe from any thread: every kernel_* call in an app goes through one lock (kwrap.c)
#include "fbgame.h"
#define PHONE_GAME_OK    FB_GAME_OK
#define PHONE_GAME_GONE  FB_GAME_GONE    // no game running (or the host hasn't said which yet: FruitBasket 0.2 hosts)
#define PHONE_GAME_FAULT FB_GAME_FAULT   // the copy failed: an unmapped address, or the game just exited
#define PHONE_GAME_WRONG FB_GAME_WRONG   // writes: the game isn't the build App(game=...) names, or its version isn't known
#define PHONE_GAME_BAD   FB_GAME_BAD
int phone_game_read(uint64_t addr, void *buf, uint32_t n);          // n bytes of the game at addr: PHONE_GAME_*
int phone_game_write(uint64_t addr, const void *buf, uint32_t n);   // writable game data only, never code
const char *phone_game_version(void);      // the running game's version, e.g. "01.002.001"; "" with no game or unreadable
int phone_game_supported(void);            // with App(game=...): 1 the running game is that build, 0 another, -1 not known
                                           // yet (no game, or its version unreadable). Without App(game=...): -1
// ---- native calls (FruitBasket 0.2.9 hosts: PH_CAP_NATIVE). phoned queues every app's calls and its own and runs them
// one at a time on the game's script thread. Blocks the calling thread until the result (up to the timeout, plus a
// moment in the queue): call it from a worker thread, never from app_tick / app_event. See docs/apps.md "Native calls".
#define PHONE_NATIVE_ANY_TIME   1                         // flags: the phone closed too (else only while it's out)
#define PHONE_NATIVE_WAIT(s)    (((unsigned)(s) & 0xff) << 8)   // flags: give up after s seconds (1..255; default 20)
#define PHONE_NATIVE_SCRIPT(id) (((unsigned)(id) & 0xffff) << 16)   // flags, with ANY_TIME: only on this script id
#define PHONE_NATIVE_OK         0
#define PHONE_NATIVE_BUSY       1   // phoned's queue is full (or an older app wrote over the call)
#define PHONE_NATIVE_TIMEOUT    2   // not done in time: not taken (withdrawn: the phone wasn't out?), or still running
#define PHONE_NATIVE_NOGAME     3   // no game, its hooks aren't in, it changed mid-call, or phoned isn't running
#define PHONE_NATIVE_BAD        4   // argc over 16, or fn 0
#define PHONE_NATIVE_OLDHOST    5   // the host is older than FruitBasket 0.2.9
#define PHONE_NATIVE_WRONG_GAME 7   // App(game=...) and the game isn't that build (or its version isn't known yet)
int phone_native(uint64_t fn, const uint64_t *args, int argc, uint64_t ret[3], unsigned flags);   // fn: the native's
                                           // handler; up to 16 args; ret: its 3 result slots (may be NULL). PHONE_NATIVE_*
// ---- game addresses (FruitBasket 0.2.9): the SDK's shared table (sdk/game/<version>.txt), checked by phoned against the
// running game. Never hard-code an address the table has: a game update fixed in FruitBasket then fixes your app too.
uint64_t phone_sym(const char *name);       // its address in this game, 0: not in the table / not this build's / not
                                           // checked yet. Look names up once per game (PHONE_EV_GAME), after phone_syms_ready
int phone_syms_ready(void);                // 1 once phoned has checked this game's addresses (a second or so after it starts)
// ---- lists (ui.list_view in layout.py; FruitBasket 0.2.9 hosts: PH_CAP_ROWS). One list per app, up to 32 rows, each
// an icon, a title, a second line and a value. Set them any time: the client keeps the latest and sends what changed.
#define PHONE_ROWS_MAX 32
#define PHONE_EV_ROW(i)        (0x100 + (i))   // event: Cross on row i
#define PHONE_EV_ROW_FOCUS(i)  (0x140 + (i))   // event: row i got the selector (ui.list_view(focus_events=True))
#define PHONE_EV_IS_ROW(ev)        ((ev) >= 0x100 && (ev) < 0x100 + PHONE_ROWS_MAX)
#define PHONE_EV_IS_ROW_FOCUS(ev)  ((ev) >= 0x140 && (ev) < 0x140 + PHONE_ROWS_MAX)
#define PHONE_EV_ROW_OF(ev)    ((ev) & 0x3f)   // the row of either
void phone_list_count(int list, int count);   // rows 0..count-1 show, the rest are hidden (list: 0)
void phone_list_row(int list, int row, int icon, const char *title, const char *subtitle);   // icon: 0 none, i: the
                                           // list's icons[i - 1] (layout.py); texts up to 255 bytes (cut at a character)
void phone_list_value(int list, int row, int32_t v);   // the row's value (ui.list_view(value=...): a number, m:ss, a bar)
void phone_list_focus(int list, int row);  // move the selector to the row (while the list has it)
int phone_lists_supported(void);           // 1: the host shows lists (PH_CAP_ROWS); 0: older, or lists are off there
// ---- text input (FruitBasket 0.2.9): the PS5 keyboard at the bottom of the screen, over the game. One at a time.
#define PHONE_TEXT_MAX       255   // UTF-16 units (most characters are one)
#define PHONE_EV_TEXT        0xF9  // event: the keyboard closed; phone_text_input_result() says how
#define PHONE_TEXT_OK        0     // accepted: the text is in out
#define PHONE_TEXT_CANCELLED 1     // the player backed out (Circle, or Cancel)
#define PHONE_TEXT_PENDING   2     // still open
#define PHONE_TEXT_BUSY      (-1)  // a keyboard is already open (this app's, or the system's)
#define PHONE_TEXT_NOGAME    (-2)  // no game, or not a game build FruitBasket knows the keyboard for
#define PHONE_TEXT_FAILED    (-3)  // it didn't open (no game memory for it, an older FruitBasket) or broke
int phone_text_input(const char *title, const char *initial, unsigned max_chars);   // open it: 0, then PHONE_EV_TEXT
                                           // later; or PHONE_TEXT_BUSY / _FAILED at once. max_chars 0: PHONE_TEXT_MAX
int phone_text_input_result(char *out, unsigned size);   // the last keyboard's PHONE_TEXT_*; out: the typed UTF-8 ("" unless OK)
// triggers the client handles: <dir>/stop (leave the phone and exit)
