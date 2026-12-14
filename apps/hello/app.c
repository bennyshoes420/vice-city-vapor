// Hello World - the smallest useful phone app (FruitBasket example, see docs/apps.md).
// Shows how long the payload has been running, counts taps on a button and lights up after ten.
#include <stdio.h>
#include "phone.h"
#include "app_gen.h"      // EV_HELLO_TAP, EV_HELLO_RESET (from the buttons in layout.py)

static int g_taps; static double g_start;

static void show_taps(void) {
    char b[64]; snprintf(b, sizeof b, "%d of 10", g_taps);
    phone_text(1, b);
    phone_int(0, g_taps < 10 ? g_taps : 10); phone_int(1, 10);   // meter: value / maximum
    phone_int(2, g_taps >= 10);                                   // the "Ten taps" line's alpha
}

void app_init(void) { show_taps(); }

void app_tick(double now) {
    if (!g_start) g_start = now;
    int s = (int)(now - g_start); char b[64];
    snprintf(b, sizeof b, "%d:%02d", s / 60, s % 60);
    phone_text(0, b);                  // sent only when it changes (once a second)
}

void app_event(int ev) {
    if (ev == EV_HELLO_TAP) g_taps++;
    if (ev == EV_HELLO_RESET) g_taps = 0;
    phone_log("taps: %d", g_taps);
    show_taps();
}
