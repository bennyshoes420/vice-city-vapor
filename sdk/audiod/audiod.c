// One loopback listener, one stream per phoned slot. Only audio_out knows the playback device.
#include <netinet/in.h>
#include <sys/socket.h>
#include <stdio.h>
#include <stdarg.h>
#include <sys/stat.h>
#include <string.h>
#include <unistd.h>
#include "phone.h"
#include "audio_proto.h"
#include "audio_out.h"

#define PRIME 512
#define AHEAD 1536
#define DELAY_MS 500
#define RING (DELAY_MS * 48 + AHEAD)
struct stream {
    uint32_t id, seq, flags, heard;
    unsigned pos, queued, active;
    int16_t ring[RING][2];  // future PCM plus the last 500 ms for independent output taps
};
static struct stream streams[PH_MAXAPPS];
static struct audio_state state;

static int eligible(const struct audio_app *a, unsigned flags) {
    if ((!state.tv_volume && !state.pad_volume) || !a->volume) return 0;
    // The app picks when it plays: while its screen is up, while the phone is out, or always.
    if (flags & PHONE_AUDIO_BACKGROUND) return 1;
    return state.phone && (a->shown || (flags & PHONE_AUDIO_PHONE_SHOWN));
}
static void flush(struct stream *s) {
    // Keep the sequence watermark even across pause, visibility changes and timeouts.
    memset(s->ring, 0, sizeof s->ring);
    s->queued = s->pos = s->active = 0;
}
static void set_state(const struct audio_state *next) {
    if (next->tv_volume > 100 || next->pad_volume > 100 ||
        next->tv_ms > DELAY_MS || next->pad_ms > DELAY_MS) return;
    for (int i = 0; i < PH_MAXAPPS; i++) if (next->apps[i].volume > 100) return;
    int moved = next->tv_ms != state.tv_ms || next->pad_ms != state.pad_ms;
    for (int i = 0; i < PH_MAXAPPS; i++) {
        const struct audio_app *a = &state.apps[i], *b = &next->apps[i];
        if (a->id != b->id || a->token != b->token || a->port != b->port)
            memset(&streams[i], 0, sizeof streams[i]);
    }
    state = *next;
    for (int i = 0; i < PH_MAXAPPS; i++) {
        struct stream *s = &streams[i];
        if (s->active && (moved || !eligible(&state.apps[i], s->flags))) flush(s);
    }
}
static void notef(const char *fmt, ...);
static void enqueue(const struct audio_packet *p, uint16_t port, uint32_t now) {
    unsigned n = p->h.frames;
    if (!port || !p->stream || !audio_flags_valid(p->flags)) return;
    for (int i = 0; i < PH_MAXAPPS; i++) {
        const struct audio_app *a = &state.apps[i];
        if (a->port != port || p->app != a->id || p->token != a->token) continue;
        struct stream *s = &streams[i];
        if (s->id && (int32_t)(p->seq - s->seq) <= 0) return;
        if (s->id != p->stream) notef("app %u: stream %u (flags %u)%s", p->app, p->stream, p->flags, eligible(a, p->flags) ? "" : ", not allowed to play now");
        if (s->id != p->stream || !n || s->queued + n > AHEAD) flush(s);
        s->id = p->stream; s->seq = p->seq; s->flags = p->flags;
        if (!n || !eligible(a, p->flags)) return;
        if (!s->queued) s->queued = PRIME;
        for (unsigned k = 0; k < n; k++)
            memcpy(s->ring[(s->pos + s->queued++) % RING], &p->pcm[k * 2], 4);
        s->active = 1; s->heard = now;
        return;
    }
    static uint32_t said; if (now - said > 10000) { said = now; notef("a packet from app %u (port %u) matches no registered app", p->app, ntohs(port)); }
}
static void receive_audio(int fd, uint32_t now) {
    union { struct audio_header h; struct audio_packet p; struct audio_state state;
            uint8_t bytes[sizeof(struct audio_packet) + 1]; } m; // catch oversize datagrams
    for (int guard = 0; guard < 64; guard++) {
        struct sockaddr_in from; socklen_t len = sizeof from;
        ssize_t n = recvfrom(fd, &m, sizeof m, MSG_DONTWAIT, (struct sockaddr *)&from, &len);
        if (n < 0) return;
        if (n < (ssize_t)sizeof m.h || m.h.version != (m.h.type == AUDIO_PCM ? AUDIO_PCM_VERSION : AUDIO_VERSION) ||
            from.sin_addr.s_addr != htonl(INADDR_LOOPBACK)) {
            static uint32_t said; if (now - said > 10000 && n >= (ssize_t)sizeof m.h) { said = now;
                notef("dropped a packet: type %u version %u from %08x:%u (%d bytes)", m.h.type, m.h.version, ntohl(from.sin_addr.s_addr), ntohs(from.sin_port), (int)n); }
            continue;
        }
        int32_t age = now - m.h.ms;
        if (age < -1) continue;
        if (m.h.type == AUDIO_STATE && from.sin_port == htons(PH_PORT) && n == sizeof m.state &&
            age <= 250 && (!state.h.version || (int32_t)(m.h.ms - state.h.ms) >= 0))
            set_state(&m.state);
        else if (m.h.type == AUDIO_PCM && m.h.frames <= AUDIO_MAX && age <= 32 &&
                 n == (ssize_t)(offsetof(struct audio_packet, pcm) + m.h.frames * 4))
            enqueue(&m.p, from.sin_port, now);
        else if (m.h.type == AUDIO_PCM) {
            static uint32_t said; if (now - said > 10000) { said = now; notef("dropped sound: %u frames, %d ms old, %d bytes", m.h.frames, (int)age, (int)n); }
        }
    }
}
static int16_t clip(int sample) {
    return sample > 32767 ? 32767 : sample < -32768 ? -32768 : sample;
}
static int mix(uint32_t now) {
    int left[AUDIO_BLOCK] = {0}, right[AUDIO_BLOCK] = {0}, mono[AUDIO_BLOCK] = {0};
    int16_t tv[2 * AUDIO_BLOCK], pad[AUDIO_BLOCK];
    if (state.h.version && (int32_t)(now - state.h.ms) > 350) set_state(&(struct audio_state){0});
    for (int i = 0; i < PH_MAXAPPS; i++) {
        struct stream *s = &streams[i];
        if (!s->active) continue;
        if (now - s->heard > 600) { flush(s); continue; }
        int tv_gain = state.tv_volume * state.apps[i].volume;
        int pad_gain = state.pad_volume * state.apps[i].volume;
        for (int k = 0; k < AUDIO_BLOCK; k++) {
            unsigned pos = s->pos;
            if (s->queued) s->queued--;
            if (s->flags & PHONE_AUDIO_TV) {
                const int16_t *v = s->ring[(pos + RING - state.tv_ms * 48) % RING];
                left[k] += v[0] * tv_gain / 10000; right[k] += v[1] * tv_gain / 10000;
            }
            if (s->flags & PHONE_AUDIO_PAD) {
                const int16_t *v = s->ring[(pos + RING - state.pad_ms * 48) % RING];
                mono[k] += (v[0] + v[1]) * pad_gain / 20000;
            }
            // Past the longest delay. Clear before this slot returns to the jitter buffer.
            memset(s->ring[(pos + AHEAD) % RING], 0, 4);
            s->pos = (pos + 1) % RING;
        }
    }
    for (int k = 0; k < AUDIO_BLOCK; k++) {
        tv[2*k] = clip(left[k]); tv[2*k+1] = clip(right[k]); pad[k] = clip(mono[k]);
    }
    return audio_out_write(tv, pad);
}

#ifndef AUDIO_DIR
#define AUDIO_DIR "/data/fruitbasket/audiod"
#endif
#define AUDIO_STOP "/data/fruitbasket/apps/audiod/stop"   // phoned's "stop": "clean" (a new build replacing this one)
static int stop_asked(void) {
#ifdef __FreeBSD__
    if (!access(AUDIO_STOP, F_OK)) { unlink(AUDIO_STOP); return 1; }
#endif
    return 0;
}
static void note(const char *message);
static void notef(const char *fmt, ...) {
    char b[200]; va_list ap; va_start(ap, fmt); vsnprintf(b, sizeof b, fmt, ap); va_end(ap); note(b);
}
static void note(const char *message) {
    FILE *f = fopen(AUDIO_DIR "/audiod.log", "a");
    if (f) { fprintf(f, "[%u ms] %s\n", audio_ms(), message); fclose(f); }
}

int main(void) {
#ifdef __FreeBSD__
    mkdir("/data/fruitbasket", 0755);
#endif
    mkdir(AUDIO_DIR, 0755);
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    struct sockaddr_in addr = { .sin_family = AF_INET, .sin_port = htons(AUDIO_PORT),
                                .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
    if (fd < 0 || bind(fd, (struct sockaddr *)&addr, sizeof addr)) {
        note("Cannot bind audio socket (already running?)");
        if (fd >= 0) close(fd);
        return 1;
    }
    addr.sin_port = htons(PH_PORT);
    struct ph_hdr ready = { .type = AUDIO_READY, .ver = PH_VER, .len = sizeof ready, .token = AUDIO_VERSION };
    // Resident: a lost speaker service (ShellUI restarted, replaced) is reconnected; apps' sound is dropped meanwhile
    for (int said = 0;; ) {
        if (audio_out_open()) {
            if (stop_asked()) { note("Stopping (a new build)"); close(fd); return 0; }
            if (!said++) note("Speaker service unavailable, retrying");
            for (uint32_t t = audio_ms(); audio_ms() - t < 2000; ) { receive_audio(fd, audio_ms()); usleep(20000); }
            continue;
        }
        said = 0;
        note("Connected to speaker service");
        uint32_t last = audio_ms() - 250;
        uint32_t previous = last + 250;
        for (;;) {
            uint32_t now = audio_ms();
            if (now - previous > 32)   // backend stalled: no catch-up playback
                for (int i = 0; i < PH_MAXAPPS; i++) if (streams[i].active) flush(&streams[i]);
            previous = now;
            if (now - last >= 250) {
                if (stop_asked()) { note("Stopping (a new build)"); audio_out_close(); close(fd); return 0; }
                sendto(fd, &ready, sizeof ready, MSG_DONTWAIT, (struct sockaddr *)&addr, sizeof addr);
                last = now;
            }
            receive_audio(fd, now);
            if (mix(now)) break;
        }
        for (int i = 0; i < PH_MAXAPPS; i++) if (streams[i].active) flush(&streams[i]);
        note("Speaker disconnected or stalled, reconnecting");
    }
}
