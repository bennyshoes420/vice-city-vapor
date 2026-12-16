// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 bennyshoes420 (Vice City Vapor: https://github.com/bennyshoes420/vice-city-vapor)
/* dial_preview.c - the heat screen on a PC, for a preview video: raw RGBA frames (build/dial-frames.raw, 256 x 256,
   30 fps) and a line per frame (build/dial-frames.txt: mode, shown temperature, seconds left, profile number).
   A red profile goes offline -> idle -> heats -> runs -> done, then a purple one heats, as app.c would drive it. */
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include "dial.h"

int main(void) {
    static uint8_t rgba[DIAL_N * DIAL_N * 4], bc7[DIAL_BC7]; static uint32_t prev[DIAL_N * DIAL_N];
    static const uint8_t col[2][3] = { { 0xe6, 0x19, 0x19 }, { 0xb7, 0x00, 0xff } };
    struct { int mode; float secs; int prof; } seq[] = {
        { DIAL_OFFLINE, 1.0f, 0 }, { DIAL_IDLE, 2.5f, 0 }, { DIAL_PREHEAT, 7, 0 }, { DIAL_ACTIVE, 5, 0 }, { DIAL_DONE, 3, 0 },
        { DIAL_IDLE, 1.5f, 1 }, { DIAL_PREHEAT, 4.5f, 1 } };
    FILE *f = fopen("build/dial-frames.raw", "wb"), *m = fopen("build/dial-frames.txt", "w");
    if (!f || !m) { perror("build/"); return 1; }
    int n = 0, blocks = 0; double T = 0, enc = 0, ren = 0;
    for (unsigned k = 0; k < sizeof seq / sizeof seq[0]; k++)
        for (float s = 0; s < seq[k].secs; s += 1 / 30.0f, T += 1 / 30.0) {
            int p = seq[k].prof;
            dial_state_t d = { seq[k].mode, s, 0, 1, { col[p][0], col[p][1], col[p][2] } };
            float temp = 73, target = p ? 480 : 562, len = 69;
            if (d.mode == DIAL_PREHEAT) { float x = s / seq[k].secs; d.heat_frac = x; temp = 84 + (target - 84) * x; }
            if (d.mode == DIAL_ACTIVE) { d.left_frac = 1 - s / seq[k].secs; temp = target; }
            if (d.mode == DIAL_DONE) temp = target - 30;
            clock_t c0 = clock(); dial_render(rgba, &d, T); ren += (double)(clock() - c0) / CLOCKS_PER_SEC;
            c0 = clock(); blocks += dial_bc7(rgba, bc7, prev); enc += (double)(clock() - c0) / CLOCKS_PER_SEC;
            fwrite(rgba, 1, sizeof rgba, f);
            fprintf(m, "%d %.0f %.0f %d\n", d.mode, temp, d.mode == DIAL_ACTIVE ? d.left_frac * len : 0, p); n++;
        }
    fclose(f); fclose(m);
    printf("%d frames: render %.1f ms, encode %.2f ms (%d of 4096 blocks changed) per frame\n", n, 1000 * ren / n, 1000 * enc / n, blocks / n);
    return 0;
}
