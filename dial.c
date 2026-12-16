// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 bennyshoes420 (Vice City Vapor: https://github.com/bennyshoes420/vice-city-vapor)
/* dial.c - see dial.h. Everything is drawn in the profile's colour, like the Puffco app: the screen behind the ring is
   that colour, very dark; the ring a darker shade; the heat arc the colour itself, with smoke (fractal noise drifting
   outward) pouring off it, thickest at the arc's head. */
#include "dial.h"
#include <math.h>
#include <string.h>
#include "peak.h"            /* build/peak.h (Makefile: art/peak_h.py, from art/peak.png): PEAK_RGBA, PEAK_LIGHT, 256 x 256 */

typedef struct { float r, g, b; } col_t;
static float clampf(float v, float a, float b) { return v < a ? a : v > b ? b : v; }
static float smooth(float e0, float e1, float x) { float t = clampf((x - e0) / (e1 - e0), 0, 1); return t * t * (3 - 2 * t); }
static col_t scale(col_t c, float k) { return (col_t){ c.r * k, c.g * k, c.b * k }; }
static void add(col_t *p, col_t c, float k) { p->r += c.r * k; p->g += c.g * k; p->b += c.b * k; }

#define PI 3.14159265f
#define TAU 6.2831853f
#define C0 128.0f            /* the centre */
#define RING 92.0f           /* the ring's radius; the smoke has the 36 texels outside it */

/* value noise on a lattice, smoothed; fbm = three octaves */
static float hash2(int x, int y) {
    uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return (float)((h ^ (h >> 16)) & 0xffff) / 65535.0f;
}
static float vnoise(float x, float y) {
    int xi = (int)floorf(x), yi = (int)floorf(y);
    float fx = x - xi, fy = y - yi;
    fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy);
    float a = hash2(xi, yi), b = hash2(xi + 1, yi), c = hash2(xi, yi + 1), d = hash2(xi + 1, yi + 1);
    return a + (b - a) * fx + (c - a) * fy + (a - b - c + d) * fx * fy;
}
static float fbm(float x, float y) { return 0.55f * vnoise(x, y) + 0.3f * vnoise(2.1f * x + 7.3f, 2.1f * y) + 0.15f * vnoise(4.3f * x, 4.3f * y + 3.1f); }

/* the profile colour at full brightness (a dark pick still lights the arc); white if it's black */
static col_t accent(const dial_state_t *s) {
    float m = s->rgb[0]; if (s->rgb[1] > m) m = s->rgb[1]; if (s->rgb[2] > m) m = s->rgb[2];
    if (m < 8) return (col_t){ 255, 255, 255 };
    return (col_t){ s->rgb[0] * 255.0f / m, s->rgb[1] * 255.0f / m, s->rgb[2] * 255.0f / m };
}

void dial_render(uint8_t *rgba, const dial_state_t *s, double tt) {
    float t = (float)fmod(tt, 1000.0);
    col_t C = accent(s);
    bool heat = s->mode == DIAL_PREHEAT || s->mode == DIAL_ACTIVE;
    float fade_in = smooth(0, 0.8f, s->since);
    /* how much of the screen is tinted: fully while heating, a breath of it when idle, none offline */
    float tint = s->mode == DIAL_OFFLINE ? 0 : heat || s->mode == DIAL_DONE ? 1 : 0.25f;
    if (heat) tint = 0.45f + 0.55f * fade_in;
    col_t bg = scale(C, 0.16f * tint);
    col_t ring = s->mode == DIAL_OFFLINE ? (col_t){ 44, 44, 48 } : scale(C, 0.30f + 0.06f * (heat ? 1 : 0));
    /* the arc: from the top, clockwise, to `frac` of the way round */
    float frac = s->mode == DIAL_PREHEAT ? clampf(s->heat_frac, 0.004f, 1) : s->mode == DIAL_ACTIVE ? clampf(s->left_frac, 0, 1) : 0;
    float arc_in = heat ? fade_in : 0;
    float smoke_k = s->mode == DIAL_PREHEAT ? 1.0f : 0.7f;
    float done_in = s->mode == DIAL_DONE ? smooth(0, 1.2f, s->since) : 0;
    /* the device: shown when idle or offline, fading out as a cycle starts and back in after it */
    bool resting = s->mode == DIAL_IDLE || s->mode == DIAL_OFFLINE;
    float dev_a = resting ? smooth(0, 0.6f, s->since) : 1 - smooth(0, 0.5f, s->since);
    float glow_k = 0.55f + 0.25f * sinf(t * 1.6f);              /* its lights breathe */

    for (int y = 0; y < DIAL_N; y++)
        for (int x = 0; x < DIAL_N; x++) {
            float dx = x + 0.5f - C0, dy = y + 0.5f - C0;
            float r = sqrtf(dx * dx + dy * dy);
            float a = atan2f(dx, -dy); if (a < 0) a += TAU;          /* 0 at the top, clockwise */
            float p = a / TAU;                                      /* 0..1 round the ring */
            float edge = 1 - smooth(100, 127, r);                   /* the tint fades out to the page's black */
            col_t o = scale(bg, edge * (0.75f + 0.25f * (1 - r / 128)));
            float v = r - RING;                                     /* outward from the ring */

            if (s->mode != DIAL_DONE) {                             /* the ring: a thin dark line (not behind the device) */
                float w = 1 - smooth(0.6f, 1.8f, fabsf(v));
                add(&o, ring, w * (1 - done_in) * (1 - (resting ? dev_a : 0)));
            }
            if (s->mode == DIAL_DONE) {                             /* 120 ticks drawing in clockwise */
                float k = p * 96, f = fabsf(k - floorf(k) - 0.5f) * TAU * RING / 96;   /* texels from the tick */
                float on = 1 - smooth(0.35f, 1.0f, f);
                float lit = smooth(p, p + 0.05f, done_in * 1.05f);
                float w = (1 - smooth(2.6f, 3.6f, fabsf(v))) * on * lit;
                add(&o, C, 0.5f * w);
            }
            if (s->mode == DIAL_IDLE) {                             /* idle: a soft glow behind the device's base */
                float gx = (x - 128.0f) / 70.0f, gy = (y - 215.0f) / 40.0f;
                add(&o, C, 0.10f * glow_k * dev_a * expf(-(gx * gx + gy * gy)));
            }
            if (frac > 0 && arc_in > 0) {
                float L = frac * TAU * RING;                         /* the arc's length in texels */
                float pos = p * TAU * RING;                          /* this pixel's place along the ring */
                float back = L - pos;                                /* how far behind the head, texels */
                /* soft ends: 3 texels at the start, 1.5 at the head */
                float inarc = smooth(-1, 3, pos) * smooth(-1.5f, 0.5f, back);
                if (inarc > 0) {
                    float w = 1 - smooth(0.8f, 2.2f, fabsf(v));
                    add(&o, C, 0.95f * w * arc_in * inarc);
                    add(&o, C, 0.30f * expf(-fabsf(v) / 4.0f) * arc_in * inarc * smooth(-1, 14, pos));   /* glow */
                }
                /* smoke: outside the ring, licking outward and back from the arc; a tall plume just behind the
                   head, a low haze along the rest. Noise skewed so its streaks lean back, drifting outward. */
                if (v > -3 && v < 36 && back > -2) {
                    float u = pos;
                    /* a crest that rises just behind the head and trails off */
                    float head = smooth(-2, 16, back) * expf(-fmaxf(back - 16, 0) / 60.0f) * clampf(L / 50, 0.3f, 1);
                    float h = 3 + 16 * head;                              /* plume height (gaussian) */
                    float su = (u + v * 0.9f) * 0.09f, sv = v * 0.09f - t * 1.5f;
                    float n = fbm(su + t * 0.25f, sv);
                    float n2 = vnoise(su * 2.6f - t * 0.5f, sv * 2.2f - t * 1.2f);
                    float vv = fmaxf(v, 0) / h, body = expf(-vv * vv);
                    float d = smooth(0.32f, 0.78f, n * 0.8f + n2 * 0.35f + 0.25f * body) * body;
                    d *= smooth(-3, 0.5f, v);                        /* none inside the ring */
                    d *= smooth(0, 10, pos);                         /* and thins at the start */
                    d *= 0.35f + 0.9f * head;
                    add(&o, C, 1.25f * d * smoke_k * arc_in);
                }
                /* the head: a white-hot dot */
                float ha = frac * TAU;
                float hx = C0 + RING * sinf(ha), hy = C0 - RING * cosf(ha);
                float hd = sqrtf((x + 0.5f - hx) * (x + 0.5f - hx) + (y + 0.5f - hy) * (y + 0.5f - hy));
                float core = 1 - smooth(1.2f, 2.6f, hd);
                add(&o, (col_t){ 255, 255, 255 }, 0.85f * core * arc_in);
                add(&o, C, 0.7f * expf(-hd / 3.5f) * arc_in);
            }
            o = scale(o, 1 - smooth(118, 127.5f, r));                /* nothing reaches the square's edge */
            if (dev_a > 0) {                                        /* the Peak Pro, its lights in the profile's colour */
                int i = y * DIAL_N + x;
                float a = PEAK_RGBA[4 * i + 3] / 255.0f * dev_a, lt = PEAK_LIGHT[i] / 255.0f;
                col_t dv = { PEAK_RGBA[4 * i], PEAK_RGBA[4 * i + 1], PEAK_RGBA[4 * i + 2] };
                if (lt > 0.6f && s->mode != DIAL_OFFLINE) add(&dv, C, lt * glow_k);          /* the light ring */
                o = (col_t){ o.r * (1 - a) + dv.r * a, o.g * (1 - a) + dv.g * a, o.b * (1 - a) + dv.b * a };
                if (lt > 0 && lt <= 0.6f && s->mode != DIAL_OFFLINE) add(&o, C, lt * glow_k * 1.7f * dev_a);   /* the glass, lit from inside */
                /* the light strip's spill onto the surface below it */
                float sy = y - 245.0f, sx = (x - 140.0f) / 40.0f;
                if (s->mode != DIAL_OFFLINE && sy > -4 && sx > -1.6f && sx < 1.6f)
                    add(&o, C, 0.35f * glow_k * dev_a * expf(-sx * sx * 1.5f) * expf(-fabsf(sy) / 5.0f));
            }
            uint8_t *q = rgba + (y * DIAL_N + x) * 4;
            q[0] = (uint8_t)clampf(o.r, 0, 255); q[1] = (uint8_t)clampf(o.g, 0, 255); q[2] = (uint8_t)clampf(o.b, 0, 255);
            q[3] = 255;
        }
}

/* BC7 mode 6, opaque: endpoints from the block's widest channel, each pixel projected onto that segment (the method
   of FruitBasket's React Native painter). Blocks go in the texture's tiled order (FruitBasket's picture.tile_order). */
static uint32_t tile_addr_n(uint32_t x, uint32_t y, uint32_t bw) {   /* block (x, y) of a texture bw blocks wide */
    uint32_t m = (y & 1) | (y >> 1 & 1) << 1 | (x & 1) << 2 | (x >> 1 & 1) << 3 | (y >> 2 & 1) << 4 | (x >> 2 & 1) << 5 |
                 (y >> 3 & 1) << 6 | (x >> 3 & 1) << 7;
    return ((y >> 4) * (bw >> 4) + (x >> 4)) << 8 | m;
}
/* n x n pixels of rgba (stride pixels a row) -> out; prev as dial_bc7's */
static int bc7_opaque(const uint8_t *rgba, int stride, int n, uint8_t *out, uint32_t *prev) {
    int changed = 0;
    for (int by = 0; by < n / 4; by++)
        for (int bx = 0; bx < n / 4; bx++) {
            int rgb[16][3]; bool dirty = !prev;
            for (int i = 0; i < 16; i++) {
                int x = bx * 4 + i % 4, y = by * 4 + i / 4;
                const uint8_t *p = rgba + (y * stride + x) * 4;
                for (int k = 0; k < 3; k++) rgb[i][k] = p[k];
                if (prev) {
                    uint32_t v = (uint32_t)p[0] << 16 | (uint32_t)p[1] << 8 | p[2];
                    if (prev[y * n + x] != v) { dirty = true; prev[y * n + x] = v; }
                }
            }
            if (!dirty) continue;
            changed++;
            int lo = 0, hi = 0, range = -1;
            for (int k = 0; k < 3; k++) {
                int a = 0, b = 0;
                for (int i = 0; i < 16; i++) { if (rgb[i][k] < rgb[a][k]) a = i; if (rgb[i][k] > rgb[b][k]) b = i; }
                if (rgb[b][k] - rgb[a][k] > range) { lo = a; hi = b; range = rgb[b][k] - rgb[a][k]; }
            }
            int den = 0, idx[16];
            for (int k = 0; k < 3; k++) { int d = rgb[hi][k] - rgb[lo][k]; den += d * d; }
            for (int i = 0; i < 16; i++) {
                int dot = 0;
                for (int k = 0; k < 3; k++) dot += (rgb[i][k] - rgb[lo][k]) * (rgb[hi][k] - rgb[lo][k]);
                int v = den ? (15 * dot + den / 2) / den : 0;
                idx[i] = v < 0 ? 0 : v > 15 ? 15 : v;
            }
            if (idx[0] >= 8) { int t = lo; lo = hi; hi = t; for (int i = 0; i < 16; i++) idx[i] = 15 - idx[i]; }
            uint64_t bits = 64, ind = 1;
            for (int k = 0; k < 3; k++) {
                bits |= (uint64_t)(rgb[lo][k] >> 1) << (7 + 14 * k);
                bits |= (uint64_t)(rgb[hi][k] >> 1) << (14 + 14 * k);
            }
            bits |= (uint64_t)0x7fff << 49;
            ind |= (uint64_t)idx[0] << 1;
            for (int i = 1; i < 16; i++) ind |= (uint64_t)idx[i] << (4 * i);
            uint8_t *blk = out + 16 * tile_addr_n((uint32_t)bx, (uint32_t)by, (uint32_t)n / 4);
            memcpy(blk, &bits, 8); memcpy(blk + 8, &ind, 8);
        }
    return changed;
}
int dial_bc7(const uint8_t *rgba, uint8_t *out, uint32_t *prev) { return bc7_opaque(rgba, DIAL_N, DIAL_N, out, prev); }
void dial_bc7_quarter(const uint8_t *rgba, int q, uint8_t *out) {
    bc7_opaque(rgba + ((q / 2) * (DIAL_N / 2) * DIAL_N + (q % 2) * (DIAL_N / 2)) * 4, DIAL_N, DIAL_N / 2, out, NULL);
}

/* ---- the profiles' colour dots: 128 x 128, a solid disc with soft edges on transparency ----
   One colour per picture, so each block is that colour with alpha 0 (index 0) to 255 (index 15): the index is the
   pixel's coverage. */
#define DOT_N 128
void dial_dot_bc7(const uint8_t rgb[3], uint8_t *out) {
    const float c = DOT_N / 2.0f, r = DOT_N * 0.344f;          /* the same disc as layout.py's placeholder */
    for (int by = 0; by < DOT_N / 4; by++)
        for (int bx = 0; bx < DOT_N / 4; bx++) {
            int idx[16];
            for (int i = 0; i < 16; i++) {
                float x = bx * 4 + i % 4 + 0.5f - c, y = by * 4 + i / 4 + 0.5f - c;
                float cov = clampf(r + 0.5f - sqrtf(x * x + y * y), 0, 1);
                idx[i] = (int)(cov * 15 + 0.5f);
            }
            /* endpoint 0: the colour, alpha 0 (p-bit 0); endpoint 1: the colour, alpha 255 (p-bit 1) */
            int lo_a = 0, hi_a = 127, swap = idx[0] >= 8;              /* the first index must be < 8 */
            if (swap) { lo_a = 127; hi_a = 0; for (int i = 0; i < 16; i++) idx[i] = 15 - idx[i]; }
            uint64_t bits = 64, ind = swap ? 0 : 1;
            for (int k = 0; k < 3; k++) {
                bits |= (uint64_t)(rgb[k] >> 1) << (7 + 14 * k);
                bits |= (uint64_t)(rgb[k] >> 1) << (14 + 14 * k);
            }
            bits |= (uint64_t)lo_a << 49 | (uint64_t)hi_a << 56 | (uint64_t)(swap ? 1 : 0) << 63;
            ind |= (uint64_t)idx[0] << 1;
            for (int i = 1; i < 16; i++) ind |= (uint64_t)idx[i] << (4 * i);
            uint8_t *blk = out + 16 * tile_addr_n((uint32_t)bx, (uint32_t)by, DOT_N / 4);
            memcpy(blk, &bits, 8); memcpy(blk + 8, &ind, 8);
        }
}

/* ---- the colour page's wheel ---- */
void dial_hsv_rgb(float h, float s, float v, uint8_t rgb[3]) {
    h = fmodf(h, 360); if (h < 0) h += 360;
    float c = v * s, x = c * (1 - fabsf(fmodf(h / 60, 2) - 1)), m = v - c, r = 0, g = 0, b = 0;
    int k = (int)(h / 60);
    switch (k) { case 0: r = c; g = x; break; case 1: r = x; g = c; break; case 2: g = c; b = x; break;
                 case 3: g = x; b = c; break; case 4: r = x; b = c; break; default: r = c; b = x; }
    rgb[0] = (uint8_t)((r + m) * 255 + 0.5f); rgb[1] = (uint8_t)((g + m) * 255 + 0.5f); rgb[2] = (uint8_t)((b + m) * 255 + 0.5f);
}
void dial_rgb_hsv(const uint8_t rgb[3], float *h, float *s, float *v) {
    float r = rgb[0] / 255.0f, g = rgb[1] / 255.0f, b = rgb[2] / 255.0f;
    float mx = fmaxf(r, fmaxf(g, b)), mn = fminf(r, fminf(g, b)), d = mx - mn, hh = 0;
    if (d > 0) hh = mx == r ? 60 * fmodf((g - b) / d, 6) : mx == g ? 60 * ((b - r) / d + 2) : 60 * ((r - g) / d + 4);
    if (hh < 0) hh += 360;
    *h = hh; *s = mx > 0 ? d / mx : 0; *v = mx;
}
void dial_wheel(uint8_t *rgba, float hue_deg, float sat, const uint8_t rgb[3]) {
    const float c = DIAL_N / 2.0f, R = 110, pi = 3.14159265f;   /* (room for the ring at the rim) */
    float a = hue_deg * pi / 180, cx = c - sinf(a) * sat * R, cy = c + cosf(a) * sat * R;   /* the ring's centre */
    const float ring = 12, stroke = 3;
    for (int y = 0; y < DIAL_N; y++)
        for (int x = 0; x < DIAL_N; x++) {
            float dx = x + 0.5f - c, dy = y + 0.5f - c, r = sqrtf(dx * dx + dy * dy);
            uint8_t w[3] = { 0, 0, 0 };
            float cov = clampf(R + 0.5f - r, 0, 1);
            if (cov > 0) {
                float h = atan2f(-dx, dy) * 180 / pi; if (h < 0) h += 360;
                dial_hsv_rgb(h, clampf(r / R, 0, 1), 1, w);
                for (int k = 0; k < 3; k++) w[k] = (uint8_t)(w[k] * cov);
            }
            /* the ring: a dark halo, a white stroke, the chosen colour inside */
            float ex = x + 0.5f - cx, ey = y + 0.5f - cy, e = sqrtf(ex * ex + ey * ey);
            float halo = clampf(ring + stroke + 2.5f - e, 0, 1) * 0.45f;
            float fill = clampf(ring - stroke * 0.5f + 0.5f - e, 0, 1);
            float line = clampf(ring + stroke * 0.5f + 0.5f - e, 0, 1) - fill;
            uint8_t *p = rgba + (y * DIAL_N + x) * 4;
            for (int k = 0; k < 3; k++) {
                float v = w[k] * (1 - halo);
                v = v * (1 - line) + 255 * line;
                v = v * (1 - fill) + rgb[k] * fill;
                p[k] = (uint8_t)clampf(v + 0.5f, 0, 255);
            }
            p[3] = 255;
        }
}

/* ---- Metrics' chart ---- */
void dial_chart(uint8_t *rgba, const int *vals, int n, float avg) {
    const int W = DIAL_N, H = DIAL_N / 2, x0 = 4, x1 = W - 4, y0 = 10, y1 = H - 6;
    int mx = 1; for (int i = 0; i < n; i++) if (vals[i] > mx) mx = vals[i];
    if (avg > mx) mx = (int)avg + 1;
    int top = mx <= 5 ? 5 : mx <= 10 ? 10 : (mx + 9) / 10 * 10;           /* a round scale */
    memset(rgba, 0, (size_t)W * H * 4);
    for (int i = 0; i < W * H; i++) { rgba[i * 4 + 3] = 255; }   /* on the page's black */
    float slot = (float)(x1 - x0) / (n > 0 ? n : 1), bw = slot * 0.62f;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            uint8_t *p = rgba + (y * W + x) * 4;
            for (int g = 0; g <= 2; g++) if (y == y1 - (y1 - y0) * g / 2) { p[0] = p[1] = p[2] = 0x2a; }   /* grid: 0, half, top */
            if (n > 0 && x >= x0 && x < x1) {
                int i = (int)((x - x0) / slot); float cx = x0 + slot * (i + 0.5f);
                float h = vals[i] > 0 ? (float)vals[i] / top * (y1 - y0) : 0;
                if (h > 0 && h < 2) h = 2;
                float ax = bw / 2 + 0.5f - fabsf(x + 0.5f - cx), ay = y + 0.5f - (y1 - h);
                float cov = clampf(ax, 0, 1) * clampf(ay + 0.5f, 0, 1) * (y < y1 ? 1 : 0);
                if (cov > 0) {
                    bool today = i == n - 1;
                    uint8_t c[3] = { today ? 0x5c : 0x2e, today ? 0xf0 : 0xc8, today ? 0x6e : 0x4a };   /* the app's green */
                    for (int k = 0; k < 3; k++) p[k] = (uint8_t)(p[k] * (1 - cov) + c[k] * cov);
                }
            }
            if (avg > 0) {
                float ya = y1 - avg / top * (y1 - y0);
                if (fabsf(y + 0.5f - ya) < 0.8f && (x / 4) % 2 == 0) { p[0] = p[1] = p[2] = 0xb0; }
            }
        }
}
