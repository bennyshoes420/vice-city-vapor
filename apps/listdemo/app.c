// List Demo - the console test for lists (ui.list_view, phone_list_*). Not served: make send APP=listdemo PS5=<ip>.
// 24 rows with icons, a second line and a count of Cross presses. Fewer / More change how many show, "To row 1" moves
// the selector back up. Triggers (files in /data/fruitbasket/apps/listdemo/): "stress" rewrites every row's second
// line once a second (on / off), "long" puts 200-byte titles in (on / off).
#include <stdio.h>
#include <string.h>
#include "phone.h"
#include "app_gen.h"

#define NROWS 24
static int g_count = 12, g_taps[NROWS], g_last = -1, g_focus = -1, g_stress, g_long;
static const char *const NAMES[] = {"Apples", "Bananas", "Cherries", "Dates", "Figs", "Grapes", "Kiwis", "Lemons"};

static void row(int i, int tick) {
    char t[256], s[64];
    if (g_long) snprintf(t, sizeof t, "%s %d - a long title to check that long text is cut with an ellipsis and does not push "
                         "the value off the row, then some more words so it goes past one hundred and twenty eight bytes", NAMES[i % 8], i + 1);
    else snprintf(t, sizeof t, "%s %d", NAMES[i % 8], i + 1);
    if (g_stress) snprintf(s, sizeof s, "Tick %d", tick); else snprintf(s, sizeof s, "Row %d of %d", i + 1, NROWS);
    phone_list_row(0, i, 1 + i % 4, t, s);
    phone_list_value(0, i, g_taps[i]);
}
static void status(void) {
    phone_text(0, phone_lists_supported() ? "Lists: on" : "Lists: off on this FruitBasket");
    char b[96]; snprintf(b, sizeof b, "%d rows. Pressed: %s%d. Selector: %s%d", g_count, g_last < 0 ? "-" : "", g_last < 0 ? 0 : g_last + 1,
                         g_focus < 0 ? "-" : "", g_focus < 0 ? 0 : g_focus + 1);
    for (char *p = b; (p = strstr(p, "-0")); ) memmove(p + 1, p + 2, strlen(p + 2) + 1);   // ("-" for none)
    phone_text(1, b);
}
void app_init(void) {
    for (int i = 0; i < NROWS; i++) row(i, 0);
    phone_list_count(0, g_count); status();
}
void app_tick(double now) {
    static int tick; static double last;
    if (phone_trigger("stress")) { g_stress = !g_stress; phone_log("stress %s", g_stress ? "on" : "off"); }
    if (phone_trigger("long")) { g_long = !g_long; phone_log("long titles %s", g_long ? "on" : "off"); for (int i = 0; i < NROWS; i++) row(i, tick); }
    if (g_stress && now - last >= 1) { last = now; tick++; for (int i = 0; i < NROWS; i++) row(i, tick); }
    status();
}
void app_event(int ev) {
    if (PHONE_EV_IS_ROW(ev)) { int i = PHONE_EV_ROW_OF(ev); g_last = i; g_taps[i]++; phone_list_value(0, i, g_taps[i]); phone_log("row %d pressed (%d)", i, g_taps[i]); }
    else if (PHONE_EV_IS_ROW_FOCUS(ev)) { g_focus = PHONE_EV_ROW_OF(ev); phone_log("row %d focused", g_focus); }
    else if (ev == EV_LISTDEMO_FEWER) { g_count = g_count >= 4 ? g_count - 4 : 0; phone_list_count(0, g_count); }
    else if (ev == EV_LISTDEMO_MORE) { g_count = g_count + 4 <= NROWS ? g_count + 4 : NROWS; phone_list_count(0, g_count); }
    else if (ev == EV_LISTDEMO_TOP) phone_list_focus(0, 0);
    status();
}
