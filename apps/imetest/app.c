// Keyboard Test (FruitBasket 0.2.9 console test, not served): phone_text_input, the PS5 keyboard over the game.
// Button "Open keyboard" or the trigger file "open" (apps/imetest/open). Results on screen and in imetest.log.
#include <stdio.h>
#include <string.h>
#include "phone.h"
#include "app_gen.h"

static char g_state[PHONE_TEXT_MAX * 3 + 32] = "Press Open keyboard";
static char g_last[PHONE_TEXT_MAX * 3 + 1] = "FruitBasket";

static void open_kb(void) {
    int r = phone_text_input("FruitBasket keyboard test", g_last, 64);
    snprintf(g_state, sizeof g_state, r ? "Couldn't open it (%d)" : "Keyboard open: type, then accept or cancel", r);
    phone_log("%s", g_state);
}
void app_init(void) { phone_text(0, g_state); }
void app_tick(double now) { (void)now; if (phone_trigger("open")) open_kb(); phone_text(0, g_state); }
void app_event(int ev) {
    if (ev == EV_IMETEST_OPEN) open_kb();
    if (ev == PHONE_EV_TEXT) {
        char t[sizeof g_last]; int r = phone_text_input_result(t, sizeof t);
        if (r == PHONE_TEXT_OK) { snprintf(g_last, sizeof g_last, "%s", t); snprintf(g_state, sizeof g_state, "Typed: \"%s\"", t); }
        else snprintf(g_state, sizeof g_state, r == PHONE_TEXT_CANCELLED ? "Cancelled" : "Failed (%d)", r);
        phone_log("%s", g_state); phone_text(0, g_state);
    }
}
