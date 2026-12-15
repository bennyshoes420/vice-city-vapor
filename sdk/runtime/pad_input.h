// Sequence-checked controller input latches pressed edges until the app polls.
#pragma once
#include <stdint.h>

#define FB_PAD_TIMEOUT 0.18

struct fb_pad_input {
    uint32_t sequence;
    double at;
    uint16_t held, pressed;
    uint8_t received, active;
};

static inline int fb_pad_fresh(const struct fb_pad_input *state, double now) {
    return state->active && now >= state->at && now - state->at <= FB_PAD_TIMEOUT;
}

static inline void fb_pad_receive(struct fb_pad_input *state, uint32_t sequence, int active,
                                  uint16_t held, double now) {
    uint32_t delta = sequence - state->sequence;
    if (state->received && (!delta || delta >= UINT32_C(0x80000000))) return;
    int fresh = fb_pad_fresh(state, now);
    if (!fresh || !active) state->pressed = 0;
    if (active) state->pressed |= held & ~(fresh ? state->held : 0);
    state->held = active ? held : 0;
    state->active = !!active;
    state->sequence = sequence;
    state->received = 1;
    state->at = now;
}

static inline int fb_pad_take(struct fb_pad_input *state, double now, uint16_t *held, uint16_t *pressed) {
    int active = fb_pad_fresh(state, now);
    *held = active ? state->held : 0;
    *pressed = active ? state->pressed : 0;
    state->pressed = 0;
    return active;
}
