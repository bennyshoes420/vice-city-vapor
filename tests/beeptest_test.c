#include <assert.h>
#include <stdlib.h>
#include <stdio.h>
#include "../apps/beeptest/app.c"

static int shown, output, opens, packets, crossings, last;
int phone_shown(void) { return shown; }
void phone_text(int i, const char *text) { assert(i == 0 && *text); }
int phone_audio_open(unsigned flags) {
    assert(!output);
    output = flags;
    packets = crossings = last = 0;
    return ++opens;
}
int phone_audio_close(int h) {
    assert(h == opens && output);
    output = 0;
    return 0;
}
int phone_audio_write(int h, const int16_t *pcm, unsigned frames) {
    assert(shown && h == opens && output && frames == 480);
    packets++;
    for (unsigned i = 0; i < frames; i++) {
        int v = pcm[i * 2];
        assert(v == pcm[i * 2 + 1] && abs(v) <= 5000);
        crossings += last <= 0 && v > 0;
        last = v;
    }
    return frames;
}
int main(void) {
    app_init();
    app_tick(1);
    assert(!opens);
    shown = 1;
    app_event(PHONE_EV_SHOWN);
    int cycles[] = { 785, 1176, 1571, 75, 75 };
    for (int ms = 0; ms <= 10060; ms += 4) {
        app_tick(2 + ms / 1000.);
        int step = ms < 9000 ? ms / 3000 : 3 + (ms - 9000) / 1000;
        int offset = ms % (step < 3 ? 3000 : 1000);
        if (offset == (step < 3 ? 1500 : 52)) {
            assert(opens == step + 1 && output == (step < 2 ? step + 1 : 3));
            assert(packets == (step < 3 ? 150 : 5) && crossings == cycles[step]);
        }
        if (offset > (step < 3 ? 1560 : 120)) assert(!output);
    }
    shown = 0;
    app_event(PHONE_EV_HIDDEN);
    app_tick(14);
    assert(!output && opens == 5);
    shown = 1;
    app_event(PHONE_EV_SHOWN);
    app_tick(15);
    assert(output == PHONE_AUDIO_TV && packets == 1);
    puts("Beeptest timing, pitch, routes and visibility passed");
}
