// Home screen pages: the pure part (no game memory, no files). host.c drives it; tests/home_pages_test.py checks it.
// Page 1 is the game's own app list (the game's apps, then as many of ours as fit). Our apps past that go to page 2:
// eight fixed tiles of our own (framework.py _pages), each showing the icon of the app phoned puts in its slot.
// GPL-3.0-or-later; see the repository LICENSE.
#pragma once
#include <stdint.h>
#include <stdlib.h>

#define HP_SLOTS 8           // page 2's tiles (PH_MAXAPPS: every app of ours fits on it)
#define HP_CAP 16            // icons page 1 holds with the card showing: 4 rows of 4 (a 5th sat under the name pill and
                             // the page dots on the console, 0.2.9)
#define HP_CAP_NOCARD 20     // without the card (about 1.5 icon rows tall): a 5th row fits
#define HP_CAP_MIN 4
#define HP_CAP_MAX 32
#define HP_NVAL 10           // values: page, focus, then the 8 tiles' icons (PhoneHome, PhoneTiles0..3: two ints each)
#define HP_FOCUS_NONE 127    // the focus value at rest: every setFocus's index past its children (nothing to take)
#define HP_FOCUS_P1 0        // after a page change (framework PG_F1 / PG_F2): the grid's focus to that page's panel, the
#define HP_FOCUS_P2 64       // panel's to its icon idx (page 1: value idx, 0..63; page 2: 64 + idx)
static inline int hp_focus_value(int page, int idx) {
    if (idx < 0) idx = 0;
    if (page == 2) return HP_FOCUS_P2 + (idx < HP_SLOTS ? idx : HP_SLOTS - 1);
    return HP_FOCUS_P1 + (idx < HP_FOCUS_P2 ? idx : HP_FOCUS_P2 - 1);
}

// D-pad past a page's end: Right on its last icon goes to the next page's first, Left on its first to the previous
// page's last (two pages: both are "the other page"). pos: bit 0 the focus is on the page's first icon, bit 1 its last.
#define HP_POS_FIRST 1
#define HP_POS_LAST 2
static inline int hp_pos(int idx, int n) { return idx < 0 || n <= 0 || idx >= n ? 0 : (idx == 0 ? HP_POS_FIRST : 0) | (idx == n - 1 ? HP_POS_LAST : 0); }
// -> +1 (Right off the last icon), -1 (Left off the first), 0: the game's own move
static inline int hp_wrap(int pos, int right, int left) {
    if (right && !left && (pos & HP_POS_LAST)) return 1;
    if (left && !right && (pos & HP_POS_FIRST)) return -1;
    return 0;
}

// How many of our n apps stay on page 1: the rest (at most HP_SLOTS) go to page 2. game = the game's own apps in the
// list (0: not known yet: no split), cap = icons page 1 holds.
static inline int hp_keep(int n, int game, int cap) {
    if (n <= 0) return 0;
    if (game <= 0 || cap <= 0) return n;
    int room = cap - game; if (room < 0) room = 0;
    if (n <= room) return n;
    if (n - room > HP_SLOTS) return n - HP_SLOTS;   // (page 2 is full: the rest stays on page 1, past its last row)
    return room;
}

// The page value the layout binds (PhoneHome int 0): 0 = no pages (page 1 alone, no dots), else the page shown (1, 2).
static inline int hp_page_value(int on2, int page) { return on2 ? (page == 2 ? 2 : 1) : 0; }

// L1 / R1 with two pages: either one goes to the other page.
static inline int hp_flip(int page) { return page == 2 ? 1 : 2; }

// The values phoned writes (g.asm pgsvc): value 2i is object i's +8, 2i + 1 its +0x18.
static inline void hp_values(uint32_t v[HP_NVAL], int page, int focus, const int icon[HP_SLOTS]) {
    v[0] = (uint32_t)page; v[1] = (uint32_t)focus;
    for (int i = 0; i < HP_SLOTS; i++) v[2 + i] = icon[i] > 0 ? (uint32_t)icon[i] : 0;
}

// A page-2 tile's focus event (CELLPHONE {ev_focus, PHONE_PG_<i>}): its slot, else -1.
static inline int hp_focus_slot(const uint32_t e4[4], uint32_t ev_focus, const uint32_t hash[HP_SLOTS]) {
    if (e4[1] != ev_focus) return -1;
    for (int i = 0; i < HP_SLOTS; i++) if (e4[2] == hash[i]) return i;
    return -1;
}

// L1 / R1 from the home screen's tab control: -1 / +1, else 0. The tab controls post their own hashes for the two keys
// (an app's too); ours is told by its HashParameter (HOME_TAB), which the event carries (seen on the console). Each
// press also comes a second time without it (the game's own page hotkey): that one is ignored, or the page flips back.
static inline int hp_tab(const uint32_t e4[4], uint32_t tab, uint32_t l1, uint32_t r1) {
    if (e4[1] != l1 && e4[1] != r1) return 0;
    if (e4[2] != tab && e4[3] != tab) return 0;
    return e4[1] == r1 ? 1 : -1;
}

// phoned/pages may hold a number: the icons page 1 holds (a test can make page 2 show with few apps). Else dflt
// (HP_CAP or HP_CAP_NOCARD: whether the home screen shows a card).
static inline int hp_cap(const char *s, int dflt) {
    if (!s) return dflt;
    while (*s == ' ' || *s == '\t' || *s == '\n' || *s == '\r') s++;
    if (*s < '0' || *s > '9') return dflt;
    char *end; long v = strtol(s, &end, 10);
    return v >= HP_CAP_MIN && v <= HP_CAP_MAX ? (int)v : dflt;
}
