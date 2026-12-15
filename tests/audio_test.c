#include <assert.h>
#include <stdio.h>
#include <netinet/in.h>
#include "audio_proto.h"

// Ephemeral ports keep these tests independent of other services and test runs.
static unsigned host_port, audio_port;
#undef PH_PORT
#undef AUDIO_PORT
#define PH_PORT host_port
#define AUDIO_PORT audio_port
#define main audiod_main
#include "../sdk/audiod/audiod.c"
#undef main
static int g_reg = 1, g_sock;
static uint32_t g_caps, g_app_id = 42, g_token = 7;
static struct sockaddr_in g_host;
#include "audio_client.inc"
#include "audio_settings.h"
static double audio_until = 10;
static struct app {
    int used, ready, shown;
    unsigned id, token;
    struct sockaddr_in addr;
    char slug[24];
} A[PH_MAXAPPS];
#include "audio_host.inc"

static int16_t tv[2 * AUDIO_BLOCK], pad[AUDIO_BLOCK];
int audio_out_open(void) { assert(0 && "duplicate reached speaker"); return -1; }
void audio_out_close(void) {}
int audio_out_write(const int16_t stereo[2 * AUDIO_BLOCK], const int16_t mono[AUDIO_BLOCK]) {
    memcpy(tv, stereo, sizeof tv); memcpy(pad, mono, sizeof pad);
    return 0;
}
static void silent(void) {
    for (int i = 0; i < AUDIO_BLOCK; i++) assert(!tv[2*i] && !tv[2*i+1] && !pad[i]);
}
static int listener(struct sockaddr_in *addr) {
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    *addr = (struct sockaddr_in){ .sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
    assert(!bind(fd, (struct sockaddr *)addr, sizeof *addr));
    socklen_t len = sizeof *addr;
    assert(!getsockname(fd, (struct sockaddr *)addr, &len));
    return fd;
}
static void packet(int fd, struct sockaddr_in to, const void *data, size_t size) {
    assert(sendto(fd, data, size, 0, (struct sockaddr *)&to, sizeof to) == (ssize_t)size);
}
static void check_settings(int host, int fd) {
    g_sock = host;
    A[0] = (struct app){1, 1, 0, 12, 45, {.sin_port = 123}, "music"};
    A[1] = (struct app){1, 1, 1, 13, 46, {.sin_port = 456}, "other"};
    unlink(AUDIO_SETTINGS);
    audio_tick(1); receive_audio(fd, audio_ms());
    assert(state.h.version == AUDIO_VERSION && state.tv_volume == 100 && state.pad_volume == 30 && state.phone);
    assert(!state.tv_ms && state.pad_ms == 220);
    // The app's own flags decide: its screen, the phone being out, or any time.
    assert(!eligible(state.apps, PHONE_AUDIO_APP_SHOWN) && eligible(state.apps + 1, PHONE_AUDIO_APP_SHOWN));
    assert(eligible(state.apps, PHONE_AUDIO_PHONE_SHOWN) && eligible(state.apps, PHONE_AUDIO_BACKGROUND));
    A[1].shown = 0;
    audio_tick(1.5); receive_audio(fd, audio_ms());
    assert(!state.phone && !eligible(state.apps, PHONE_AUDIO_PHONE_SHOWN) && !eligible(state.apps + 1, PHONE_AUDIO_APP_SHOWN));
    assert(eligible(state.apps, PHONE_AUDIO_BACKGROUND) && eligible(state.apps + 1, PHONE_AUDIO_BACKGROUND));
    A[1].shown = 1;
    struct audio_settings prefs = audio_load();
    prefs.tv_volume = 35; prefs.pad_volume = 65; prefs.pad_ms = 50;
    FILE *f = fopen(AUDIO_SETTINGS, "wb");
    assert(f && fwrite(&prefs, sizeof prefs, 1, f) && !fclose(f));
    audio_tick(2); receive_audio(fd, audio_ms());
    assert(state.tv_volume == 35 && state.pad_volume == 65 && !state.tv_ms && state.pad_ms == 50);
    prefs.version = 2;  // another build's file: the defaults
    f = fopen(AUDIO_SETTINGS, "wb");
    assert(f && fwrite(&prefs, sizeof prefs, 1, f) && !fclose(f));
    assert(audio_load().tv_volume == 100);
    streams[0].active = 1; streams[0].queued = 512; streams[0].flags = PHONE_AUDIO_BACKGROUND;
    prefs.version = 3; prefs.tv_volume = prefs.pad_volume = 0;
    f = fopen(AUDIO_SETTINGS, "wb");
    assert(f && fwrite(&prefs, sizeof prefs, 1, f) && !fclose(f));
    audio_tick(5); receive_audio(fd, audio_ms());
    assert(!state.tv_volume && !state.pad_volume && !streams[0].active && !streams[0].queued);
    unlink(AUDIO_SETTINGS);
}
int main(void) {
    assert(phone_audio_open(PHONE_AUDIO_TV) == -1);
    assert(phone_audio_write(-1, NULL, 1) == -1 && phone_audio_pause(-1, 1) == -1 && phone_audio_close(-1) == -1);
    struct sockaddr_in app, dest;
    int host = listener(&g_host), fd = listener(&dest);
    host_port = ntohs(g_host.sin_port); audio_port = ntohs(dest.sin_port);
    assert(audiod_main() == 1);  // already bound, must exit before connecting
    check_settings(host, fd);
    g_sock = listener(&app);
    uint32_t now = audio_ms();
    struct audio_state cfg = { .h = { AUDIO_VERSION, AUDIO_STATE, 0, now }, .tv_volume = 100, .pad_volume = 30, .phone = 1,
        .apps = {{42, 7, app.sin_port, 1, 100}, {43, 8, 123, 0, 100}} };
    packet(host, dest, &cfg, sizeof cfg);
    g_caps = PH_CAP_AUDIO;
    assert(phone_audio_open(0) == -1 && phone_audio_open(13) == -1);
    int h = phone_audio_open(PHONE_AUDIO_TV | PHONE_AUDIO_PAD);
    assert(h > 0 && phone_audio_open(1) == -1);
    int16_t pcm[1024] = {30000, -20000};
    assert(phone_audio_write(h, pcm, 513) == 512);
    now = audio_ms(); receive_audio(fd, now);
    struct audio_packet p = { .h = { AUDIO_PCM_VERSION, AUDIO_PCM, 1, now }, .app = 43, .token = 8,
        .stream = 1, .seq = 1, .flags = PHONE_AUDIO_TV | PHONE_AUDIO_BACKGROUND, .pcm = {10000, -20000} };
    enqueue(&p, 123, now);
    mix(now); silent(); mix(now); silent(); mix(now);
    assert(tv[0] == 32767 && tv[1] == -32768 && pad[0] == 1500);
    mix(now); silent();
    assert(!phone_audio_pause(h, 1) && !phone_audio_write(h, pcm, 1));
    assert(!phone_audio_pause(h, 0) && phone_audio_write(h, pcm, 1) == 1);
    assert(!phone_audio_close(h) && phone_audio_write(h, pcm, 1) == -1);
    now = audio_ms(); receive_audio(fd, now);
    for (int i = 0; i < 4; i++) { mix(now); silent(); }

    // Old sequence, wrong registration, wrong source, short packet and stale timestamp.
    p.app = 42; p.token = 7; p.seq = 1; p.flags = PHONE_AUDIO_TV;
    size_t n = offsetof(struct audio_packet, pcm) + 4;
    packet(g_sock, dest, &p, n);
    p.seq = 100; p.token++; packet(g_sock, dest, &p, n); p.token--;
    packet(host, dest, &p, n); packet(g_sock, dest, &p, n - 1);
    p.h.ms = now - 33; packet(g_sock, dest, &p, n);
    receive_audio(fd, now);
    assert(!streams[0].active);

    cfg.apps[0].shown = 0; cfg.tv_volume = cfg.apps[0].volume = 50; cfg.pad_ms = 5;
    set_state(&cfg);
    enqueue(&p, app.sin_port, now); assert(!streams[0].active);
    p.flags = PHONE_AUDIO_PHONE_SHOWN | PHONE_AUDIO_TV | PHONE_AUDIO_PAD;
    p.seq++; enqueue(&p, app.sin_port, now);
    mix(now); silent(); mix(now); silent(); mix(now);
    assert(tv[0] == 2500 && tv[1] == -5000 && !pad[0] && pad[240] == -750);
    // After a full ring turn, the old impulse must not leak into a new prime.
    for (int i = 0; i < 97; i++) { mix(now); silent(); }
    p.seq++; enqueue(&p, app.sin_port, now);
    mix(now); silent(); mix(now); silent();
    cfg.phone = 0; set_state(&cfg);
    p.seq++; enqueue(&p, app.sin_port, now); assert(!streams[0].active);
    p.flags = PHONE_AUDIO_BACKGROUND | PHONE_AUDIO_TV;
    p.seq++; enqueue(&p, app.sin_port, now); assert(streams[0].active);
    cfg.tv_ms = 500; set_state(&cfg);
    p.seq++; enqueue(&p, app.sin_port, now);
    for (int i = 0; i < 95; i++) { mix(now); silent(); }
    mix(now); assert(tv[192 * 2] == 2500);
    for (int i = 0; i < 100; i++) mix(now);   // (the rest of it plays out)
    p.seq++; enqueue(&p, app.sin_port, now);
    cfg.h.ms = now + 601; set_state(&cfg); mix(now + 601); silent();
    assert(!streams[0].active);
    p.seq++; enqueue(&p, app.sin_port, now + 601);
    mix(now + 952); silent(); assert(!state.h.version && !streams[0].active);
    // A burst larger than the queue keeps only fresh audio. Replacing the app revokes it.
    cfg.tv_ms = 0; cfg.h.ms = now; set_state(&cfg);
    p.h.frames = AUDIO_MAX;
    for (int i = 1; i <= 3; i++) {
        p.pcm[0] = 1000 * i; p.seq++; enqueue(&p, app.sin_port, now);
    }
    mix(now); silent(); mix(now); silent(); mix(now); assert(tv[0] == 750);
    cfg.apps[0].token++; set_state(&cfg);
    p.seq++; enqueue(&p, app.sin_port, now); assert(!streams[0].active);
    puts("audio client, UDP, mixing, policy, delay and timeouts passed");
}
