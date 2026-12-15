#include <math.h>
#include "phone.h"

static int handle;
static double start;
static unsigned sent, current;

void app_init(void) {}

void app_event(int ev) {
    if (ev == PHONE_EV_HIDDEN || ev == PHONE_EV_SHOWN) {
        if (handle > 0) phone_audio_close(handle);
        handle = 0;
        start = 0;
        sent = 0;
    }
}

void app_tick(double now) {
    if (phone_shown() != 1) return;
    static const unsigned outputs[] = { PHONE_AUDIO_TV, PHONE_AUDIO_PAD, PHONE_AUDIO_TV | PHONE_AUDIO_PAD };
    static const char *labels[] = { "TV", "DualSense", "Both", "Clicks" };
    static const int hz[] = { 523, 784, 1047, 1500 };
    // 10 ms packets. Skip missed packets after a stall.
    if (!start) start = now;
    unsigned tick = (unsigned)((now - start) * 100);
    if (tick < sent) return;
    unsigned step = tick < 900 ? tick / 300 : 3;
    unsigned offset = tick % (step == 3 ? 100 : 300);
    unsigned duration = step == 3 ? 5 : 150;
    if (handle > 0 && current != step) {
        phone_audio_close(handle);
        handle = 0;
    }
    if (offset >= duration) {
        if (handle > 0 && offset >= duration + 5) {
            phone_audio_close(handle);
            handle = 0;
            phone_text(0, "Pause");
        }
        return;
    }
    if (handle <= 0) {
        handle = phone_audio_open(outputs[step < 3 ? step : 2]);
        if (handle <= 0) {
            phone_text(0, "No audio");
            start = 0;
            sent = 0;
            return;
        }
        current = step;
        phone_text(0, labels[step]);
    }
    int16_t pcm[960];
    for (int i = 0; i < 480; i++) {
        int j = offset * 480 + i;
        int end = duration * 480 - 1 - j;
        double gain = j < 48 ? j / 48. : end < 48 ? end / 48. : 1.;
        pcm[2*i] = pcm[2*i+1] = 5000 * gain * sin(6.283185307179586 * hz[step] * j / 48000);
    }
    phone_audio_write(handle, pcm, 480);
    sent = tick + 1;
}
