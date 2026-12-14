// Shared by FruitBasket and phoned. A missing file means the defaults.
#pragma once
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include "audio_proto.h"

#define AUDIO_SETTINGS FB_ROOT "/audio.settings"
// The App audio page's speaker settings. When an app plays is up to the app (phone_audio_open's flags).
struct audio_settings {
    uint8_t version, tv_volume, pad_volume, unused;
    uint16_t pad_ms;  // the controller held back so it lines up with the TV
};

static inline struct audio_settings audio_load(void) {
    const struct audio_settings defaults = { .version = 3, .tv_volume = 100, .pad_volume = 30, .pad_ms = 220 };
    struct audio_settings p;
    FILE *f = fopen(AUDIO_SETTINGS, "rb");
    if (!f) return defaults;
    size_t n = fread(&p, 1, sizeof p, f);
    fclose(f);
    if (n != sizeof p || p.version != 3 || p.tv_volume > 100 || p.pad_volume > 100 || p.pad_ms > 500) return defaults;
    return p;
}

static inline struct audio_state audio_policy(const struct audio_settings *p) {
    return (struct audio_state){ .tv_volume = p->tv_volume, .pad_volume = p->pad_volume, .pad_ms = p->pad_ms };
}
