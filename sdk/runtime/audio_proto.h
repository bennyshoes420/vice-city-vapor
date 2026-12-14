// App audio (PCM v1, state v4). Loopback UDP, little endian. Source port ties PCM to the app's phoned registration.
#pragma once
#include "proto.h"
#include <time.h>

#define AUDIO_PORT 9121
#define AUDIO_READY 32      // ph_hdr from AUDIO_PORT to PH_PORT, token = AUDIO_VERSION
#define AUDIO_VERSION 4
#define AUDIO_PCM_VERSION 1
#define AUDIO_MAX 512
#define AUDIO_PCM 1
#define AUDIO_STATE 2
struct audio_header { uint8_t version, type; uint16_t frames; uint32_t ms; };
struct audio_packet {
    struct audio_header h;
    uint32_t app, token, stream, seq, flags;
    int16_t pcm[2 * AUDIO_MAX];  // zero frames flushes the stream
};
struct audio_app {
    uint32_t id, token;
    uint16_t port;              // network order
    uint8_t shown, volume;
};
struct audio_state {
    struct audio_header h;
    uint16_t tv_ms, pad_ms;
    uint8_t phone, tv_volume, pad_volume;
    struct audio_app apps[PH_MAXAPPS];
};

static inline int audio_flags_valid(unsigned flags) {
    // phone.h: low two bits select outputs, next two encode visibility (0, 1 or 2).
    return (flags & 3) && (flags >> 2) <= 2;
}

static inline uint32_t audio_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint32_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}
