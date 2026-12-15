// Negotiate separate TV and controller samples. Legacy v7 has only one stereo bus.
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#include "audio_out.h"
#include "audio_proto.h"
#include "spk_proto.h"
#ifndef AUDIO_DIR
#define AUDIO_DIR "/data/fruitbasket/audiod"
#endif
#ifdef __FreeBSD__
#include <stdarg.h>
#include <stdio.h>
#include "inject.h"
#endif

static int speaker = -1;
static unsigned route;
static uint32_t version;

static int send_all(const void *data, size_t len) {
    const char *p = data;
    while (len) {
        ssize_t n = send(speaker, p, len, MSG_NOSIGNAL);
        if (n <= 0) return -1;
        p += n;
        len -= n;
    }
    return 0;
}
static int command(unsigned type, unsigned value) {
    struct spk_hdr h = { SPK_MAGIC, type, value };
    return send_all(&h, sizeof h);
}
static int query(unsigned type, uint32_t *value) {
    return command(type, type == SPK_HELLO ? SPK_VERSION : 0) || recv(speaker, value, sizeof *value, MSG_WAITALL) != sizeof *value;
}
static int wait_depth(unsigned limit) {
    uint32_t start = audio_ms(), depth;
    do {
        if (query(SPK_STAT, &depth)) return -1;
        if (depth <= limit) return 0;
        usleep(1500);
    } while (audio_ms() - start < 500);
    return -1;
}
static int submit(const int16_t *pcm, unsigned frames) {
    return command(SPK_PCM, frames * 4) || send_all(pcm, frames * 4);
}

static int speaker_connect(void) {
    struct sockaddr_in addr = { .sin_family = AF_INET, .sin_port = htons(SPK_PORT),
                                .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
    struct timeval timeout = { 1, 0 };
    int one = 1;
    // v7 starts at 4800 frames. Prime with silence before advertising readiness.
    static const int16_t silence[2 * 19 * AUDIO_BLOCK];
    speaker = socket(AF_INET, SOCK_STREAM, 0);
    route = SPK_TV;
    if (speaker < 0) return -1;
    if (setsockopt(speaker, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof timeout) ||
        setsockopt(speaker, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof timeout) ||
        setsockopt(speaker, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one) ||
        connect(speaker, (struct sockaddr *)&addr, sizeof addr) ||
        query(SPK_HELLO, &version) || (version != 7 && version != SPK_VERSION)) goto fail;
    if (version == 8) route = SPK_TV | SPK_PAD;
    if (command(SPK_FLUSH, 0) || command(SPK_ROUTE, route) ||
        (version == 7 && submit(silence, 19 * AUDIO_BLOCK)) || wait_depth(768)) goto fail;
    return 0;
fail:
    close(speaker);
    return -1;
}

void audio_out_close(void) {
    if (speaker < 0) return;
    command(SPK_ROUTE, 0); close(speaker); speaker = -1;
}

int audio_out_write(const int16_t tv[2 * AUDIO_BLOCK], const int16_t pad[AUDIO_BLOCK]) {
    if (version == 8) {
        int16_t buses[3 * AUDIO_BLOCK];
        for (int i = 0; i < AUDIO_BLOCK; i++) {
            buses[3*i] = tv[2*i];
            buses[3*i+1] = tv[2*i+1];
            buses[3*i+2] = pad[i];
        }
        if (command(SPK_BUSES, sizeof buses) || send_all(buses, sizeof buses) || wait_depth(768)) goto fail;
        return 0;
    }
    int stereo = 0, mono = 0, shared = 1;
    for (int i = 0; i < AUDIO_BLOCK; i++) {
        stereo |= tv[2*i] | tv[2*i+1];
        mono |= pad[i];
        // Applying gain before or after downmix can round one sample unit apart.
        int diff = (tv[2*i] + tv[2*i+1]) / 2 - pad[i];
        if (diff < -1 || diff > 1) shared = 0;
    }
    // v7 has one stereo bus. Prefer TV over leaking unrelated audio onto either output.
    unsigned next = stereo ? (mono && shared ? SPK_TV | SPK_PAD : SPK_TV) : mono ? SPK_PAD : route;
    int16_t both[2 * AUDIO_BLOCK];
    if (!stereo && mono) {
        for (int i = 0; i < AUDIO_BLOCK; i++) both[2*i] = both[2*i+1] = pad[i];
        tv = both;
    }
    // Route applies to already queued samples too.
    if (next != route) {
        if (wait_depth(0) || command(SPK_ROUTE, next)) goto fail;
        route = next;
    }
    if (!submit(tv, AUDIO_BLOCK) && !wait_depth(768)) return 0;
fail:
    close(speaker);
    return -1;
}

#ifdef __FreeBSD__
// Starting the speaker service (FruityMusic's, src/spk/spk.c ensure()): it is injected into SceShellUI, which pauses
// ShellUI for a few seconds, so only while no game runs (a failure mid-game would take the game down). Mid-game we only
// connect. An older v7 service (single client) is replaced by v8 the same way, also only with no game running.
extern const uint8_t spk_service_elf[];
void kwrap_lock(void) {}     // audiod injects from its only thread
void kwrap_unlock(void) {}
static void say(const char *fmt, ...) {
    FILE *f = fopen(AUDIO_DIR "/audiod.log", "a"); if (!f) return;
    va_list ap; va_start(ap, fmt); fprintf(f, "[%u ms] ", audio_ms()); vfprintf(f, fmt, ap); va_end(ap); fputc('\n', f); fclose(f);
}
static uint32_t g_injected; static int g_injects;   // each try pauses ShellUI for a few seconds: one per 30 s, 6 a run
// Only v8 is used: v7 (FruityMusic 0.2.3 and older start it) takes one client, and using it cut FruityMusic's own
// music off (and FruityMusic cut ours). A v7 one is replaced once no game runs (a closing game stays listed a moment:
// we retry); FruityMusic 0.2.3 is happy with v8 (it answers its legacy hello as v7 and mixes it with us).
int audio_out_open(void) {
    int game = inj_find("eboot.bin") > 0;
    if (!speaker_connect()) {
        if (version >= 8) return 0;
        close(speaker); speaker = -1;
        if (game) return -1;
        if (!speaker_connect()) {   // (a fresh connection: the hello above made us its client)
            say("speaker service v%u: replacing it with v8 (no game running)", version);
            command(SPK_QUIT, 0); close(speaker); speaker = -1; usleep(300000);
        }
    }
    if (game || g_injects >= 6 || (g_injects && audio_ms() - g_injected < 30000)) return -1;
    pid_t pid = inj_find("SceShellUI");
    if (pid <= 0) { say("SceShellUI not found"); return -1; }
    g_injects++; g_injected = audio_ms();
    say("starting the speaker service in SceShellUI (pid %d)", (int)pid);
    if (inj_run(pid, spk_service_elf, say)) { say("could not start the speaker service"); return -1; }
    for (int i = 0; i < 30; i++) { usleep(100000); if (!speaker_connect() && version >= 8) return 0; }
    say("the speaker service did not come up");
    return -1;
}
#else
int audio_out_open(void) { return speaker_connect(); }
#endif
