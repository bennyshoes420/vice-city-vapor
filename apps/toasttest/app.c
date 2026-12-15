// Toast Test - the console test for the game's own toasts and help text (phone_toast / phone_help_text, FruitBasket
// 0.2.9). Not served: make send APP=toasttest PS5=<ip>. phoned doesn't post them while phoned/no_toasts exists.
// Buttons: "Toast" posts a toast (title "FruitBasket", body "Hello from the phone"), "Help text" a help text.
// Triggers (create the file in /data/fruitbasket/apps/toasttest/; each runs once):
//   toast / help   the same as the buttons (with the phone put away)
//   empty          a toast with a title and no body
//   long           a toast with a 200-byte body
//   five           five toasts, 2.5 s apart (the feed's stacking; phoned allows one per 2 s)
//   burst          two toasts at once: the second should come back LIMITED
//   watch          read only, works with posting off: for 60 s, log every item the game itself puts in its feed (the
//                  ring of the manager at FEED_MGR): channel, vtable, category, duration and texts. Make the game show
//                  a toast (a save, a stunt jump, an unlock) or a help text meanwhile
// Results go to toasttest.log and the screen; phoned.log says whether the game took each one ("game toasts: ...").
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "phone.h"
#include "app_gen.h"

static const char *rc_name(int rc) {
    switch (rc) {
    case 0: return "OK"; case PHONE_TOAST_LIMITED: return "LIMITED"; case PHONE_TOAST_BUSY: return "BUSY"; case PHONE_TOAST_OFF: return "OFF";
    case PHONE_TOAST_NOGAME: return "NOGAME"; case PHONE_TOAST_BAD: return "BAD"; case PHONE_TOAST_NOHOST: return "NOHOST"; default: return "?"; }
}
static char g_last[128];
static int g_five; static double g_next;
static void result(const char *what, int rc) {
    snprintf(g_last, sizeof g_last, "%s: %s", what, rc_name(rc));
    phone_log("%s: %s (%d)", what, rc_name(rc), rc);
}
static void toast(const char *what, const char *title, const char *body) { result(what, phone_toast(title, body)); }
static void status(void) {
    phone_text(0, phone_toasts_supported() ? "Game toasts: on" : "Game toasts: off in phoned");
    phone_text(1, g_last[0] ? g_last : "Press a button");
}
// ---- watch (read only): the feed manager's ring, as phoned's checks and fs.asm see it (docs/internals.md "Game toasts")
static volatile int g_watching;
static void watch_text(const char *what, uint64_t p) {
    char b[129] = ""; if (p && phone_game_read(p, b, 128) == PHONE_GAME_OK) b[128] = 0; else snprintf(b, sizeof b, "(none)");
    phone_log("  %s: \"%s\"", what, b);
}
static void *watch(void *arg) {
    (void)arg;
    uint64_t at = phone_sym("FEED_MGR"), mgr = 0;
    if (!at || phone_game_read(at, &mgr, 8) || !mgr) { phone_log("watch: FEED_MGR not known or not set (%#llx)", (unsigned long long)at); g_watching = 0; return NULL; }
    uint32_t r[3]; if (phone_game_read(mgr + 0x1488, r, 12)) { g_watching = 0; return NULL; }
    phone_log("watch: feed manager %#llx, ring %u, read %u, written %u (60 s)", (unsigned long long)mgr, r[0], r[1], r[2]);
    uint32_t head = r[2]; double end = phone_now() + 60;
    while (phone_now() < end) {
        uint32_t h; if (phone_game_read(mgr + 0x1490, &h, 4)) break;
        for (; head != h; head++) {
            uint64_t slots = 0; struct { uint32_t one, ch; uint64_t item; } sl = {0, 0, 0}; uint8_t it[0xc0];
            if (!r[0] || phone_game_read(mgr + 0x14a0, &slots, 8) || phone_game_read(slots + (uint64_t)(head & (r[0] - 1)) * 24, &sl, sizeof sl)) continue;
            if (!sl.item || phone_game_read(sl.item, it, sl.ch == 4 ? 0x58 : 0xc0)) { phone_log("watch: slot %u: channel %u, item %#llx unreadable", head, sl.ch, (unsigned long long)sl.item); continue; }
            uint64_t vt, s1, s2; uint32_t cat, ch, dur; memcpy(&vt, it, 8); memcpy(&cat, it + 0x2c, 4); memcpy(&ch, it + 0x40, 4); memcpy(&dur, it + 0x44, 4);
            float f; memcpy(&f, &dur, 4);
            phone_log("watch: slot %u: %u, channel %u, item %#llx: vtable %#llx, category %#x, channel field %u, duration %.2f, +0x4b %u, +0x7d %u, +0x80 %#x",
                      head, sl.one, sl.ch, (unsigned long long)sl.item, (unsigned long long)vt, cat, ch, f, it[0x4b], sl.ch == 4 ? 0 : it[0x7d], sl.ch == 4 ? 0 : *(uint32_t *)(it + 0x80));
            if (sl.ch == 4) { memcpy(&s1, it + 0x50, 8); watch_text("BodyRaw", s1); }
            else { memcpy(&s1, it + 0x90, 8); memcpy(&s2, it + 0xa0, 8); watch_text("TitleRaw", s1); watch_text("DescriptionRaw", s2); }
        }
        usleep(2000);
    }
    phone_log("watch: done"); g_watching = 0; return NULL;
}

void app_init(void) { status(); }
void app_tick(double now) {
    if (phone_trigger("toast")) toast("toast", "FruitBasket", "Hello from the phone");
    if (phone_trigger("help")) result("help text", phone_help_text("FruitBasket help text: hello from the phone"));
    if (phone_trigger("empty")) toast("toast, no body", "FruitBasket", "");
    if (phone_trigger("long")) toast("toast, 200-byte body", "FruitBasket",
        "A long body to see how the game's toast wraps or cuts text: the quick brown fox jumps over the lazy dog, then "
        "it does it again, and once more so this goes past two hundred bytes of text.");
    if (phone_trigger("burst")) { toast("burst 1", "FruitBasket", "Burst 1"); toast("burst 2 (should be LIMITED)", "FruitBasket", "Burst 2"); }
    if (phone_trigger("five")) { g_five = 5; g_next = now; }
    if (phone_trigger("watch") && !g_watching) { pthread_t th; g_watching = 1; if (pthread_create(&th, NULL, watch, NULL)) g_watching = 0; else pthread_detach(th); }
    if (g_five && now >= g_next) { char b[32]; snprintf(b, sizeof b, "Toast %d of 5", 6 - g_five); toast(b, "FruitBasket", b); g_five--; g_next = now + 2.5; }
    status();
}
void app_event(int ev) {
    if (ev == EV_TOASTTEST_TOAST) toast("toast", "FruitBasket", "Hello from the phone");
    else if (ev == EV_TOASTTEST_HELP) result("help text", phone_help_text("FruitBasket help text: hello from the phone"));
    status();
}
