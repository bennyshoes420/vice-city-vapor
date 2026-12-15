// first_open.h - the first phone open of a game (docs/internals.md "First phone open"). phoned's one-time setup
// (models, icons, grid entry objects, page objects) can only start once the phone's UI is up: every class it makes
// objects of is learnt from the phone's bindings. These keep that setup short and show its result once:
//  * fo_hold: hold something back while a condition lasts, at most `max` s; after that let it go until the condition
//    clears (then a later one is held again)
//  * fo_seen / fo_fast: poll fast while the setup chain moves (the allocation request changed within `window` s), not
//    while a request sits untaken (the phone closed: its script doesn't run)
// Pure: no game memory, no clock of its own (tests/first_open_test.py).
#ifndef FIRST_OPEN_H
#define FIRST_OPEN_H
#include <stdint.h>

#define FO_HOLD_MAX 3.0   // s the first list waits for page 2 and icons on their way, at most (then as before)
#define FO_FAST_S   0.5   // s of 1 ms polls after the allocation request last changed

struct fo_hold { double t0; int expired; };
static int fo_hold(struct fo_hold *h, int want, double t, double max) {   // 1: hold
    if (!want) { h->t0 = 0; h->expired = 0; return 0; }
    if (h->expired) return 0;
    if (!h->t0) h->t0 = t;
    if (t - h->t0 > max) { h->expired = 1; return 0; }
    return 1;
}

struct fo_fast { uint32_t last; double t; };
static void fo_seen(struct fo_fast *f, uint32_t req, double t) { if (req != f->last) { f->last = req; f->t = t; } }
static int fo_fast(const struct fo_fast *f, double t, double window) { return f->t > 0 && t - f->t < window && t >= f->t; }
static void fo_forget(struct fo_fast *f) { f->last = 0; f->t = 0; }
#endif
