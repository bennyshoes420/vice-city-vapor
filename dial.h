// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 bennyshoes420 (Vice City Vapor: https://github.com/bennyshoes420/vice-city-vapor)
/* dial.h - Home's picture: the Peak Pro lit in the profile's colour, and the animated heat screen, modelled on the Puffco app's: a thin ring on a background tinted
   with the heat profile's colour, an arc that grows clockwise from the top while the chamber heats with smoke pouring
   off it, and a ring of ticks when the cycle is done. Drawn in C, 256 x 256, sent as BC7 at up to 30 fps on the live
   page. The temperature and the state are labels over it (layout.py), so they stay sharp. */
#ifndef PUFFCO_DIAL_H
#define PUFFCO_DIAL_H
#include <stdint.h>
#include <stdbool.h>

#define DIAL_N    256
#define DIAL_BC7  (DIAL_N * DIAL_N)        /* bytes of one BC7 frame (16 bytes per 4 x 4 block) */

enum { DIAL_OFFLINE, DIAL_IDLE, DIAL_PREHEAT, DIAL_ACTIVE, DIAL_DONE };

typedef struct {
    int     mode;           /* DIAL_* */
    float   since;          /* seconds in this mode (fades, the ticks drawing in) */
    float   heat_frac;      /* DIAL_PREHEAT: 0 at the start temperature .. 1 at the target */
    float   left_frac;      /* DIAL_ACTIVE: the part of the cycle still to go, 1 -> 0 */
    uint8_t rgb[3];         /* the heat profile's colour (the Puffco's own) */
} dial_state_t;

/* one frame at time t (seconds) into rgba (DIAL_N x DIAL_N x 4) */
void dial_render(uint8_t *rgba, const dial_state_t *s, double t);
/* rgba -> BC7 mode 6 in the texture's tiled order. prev (DIAL_N x DIAL_N, may be NULL) skips 4 x 4 blocks that didn't
   change since the last call; returns how many blocks were encoded */
int dial_bc7(const uint8_t *rgba, uint8_t *out, uint32_t *prev);
/* a 128 x 128 disc in rgb on transparency, BC7 (DIAL_DOT_BC7 bytes): a profile's colour in its list row */
#define DIAL_DOT_BC7 (128 * 128)
void dial_dot_bc7(const uint8_t rgb[3], uint8_t *out);
/* the colour page's wheel (DIAL_N x DIAL_N, on black, for dial_bc7): hue around it (red at the bottom, then clockwise
   yellow, green, cyan, blue, magenta, as the Puffco app's), white in the middle (saturation grows outward), at full
   brightness; a ring at (hue_deg, sat) filled with the colour as it will be sent (rgb, brightness included). */
void dial_wheel(uint8_t *rgba, float hue_deg, float sat, const uint8_t rgb[3]);
/* quarter q (0 top left, 1 top right, 2 bottom left, 3 bottom right) of a DIAL_N frame -> a 128 x 128 BC7 picture
   (DIAL_DOT_BC7 bytes, opaque) */
void dial_bc7_quarter(const uint8_t *rgba, int q, uint8_t *out);
/* Metrics' chart into the top half of a DIAL_N frame (256 x 128; send quarters 0 and 1): n bars of vals (dabs a day,
   oldest first, the last one today, drawn brighter), a dashed line at avg (<= 0: none), faint grid lines */
void dial_chart(uint8_t *rgba, const int *vals, int n, float avg);
/* hue (degrees), saturation and value (0..1) -> rgb, and back */
void dial_hsv_rgb(float h, float s, float v, uint8_t rgb[3]);
void dial_rgb_hsv(const uint8_t rgb[3], float *h, float *s, float *v);
#endif
