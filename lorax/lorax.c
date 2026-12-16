// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 bennyshoes420 (Vice City Vapor: https://github.com/bennyshoes420/vice-city-vapor)
/* lorax.c - Puffco's Lorax protocol over GATT (see lorax.h). */
#include "lorax.h"
#include "sha256.h"
#include <stdio.h>
#include <string.h>
#include <errno.h>

#define LOG(...) fprintf(stderr, "[lorax] " __VA_ARGS__)
#define REPLY_MS 1500

/* the "lorax" unlock key, base64 ZMZFYlbyb1scoSc3pd1x+w== (PuffcoBLE UnlockKeys.LORAX_KEY) */
static const uint8_t LORAX_KEY[16] = { 0x64, 0xC6, 0x45, 0x62, 0x56, 0xF2, 0x6F, 0x5B,
                                       0x1C, 0xA1, 0x27, 0x37, 0xA5, 0xDD, 0x71, 0xFB };

static void on_reply(uint16_t handle, const uint8_t *d, uint16_t len, void *user) {
    (void)handle;
    lorax_t *l = user;
    if (len < 3) return;
    l->reply_seq = d[0] | (d[1] << 8); l->reply_status = d[2];
    l->reply_len = (uint16_t)(len - 3 < (int)sizeof l->reply_buf ? len - 3 : (int)sizeof l->reply_buf);
    memcpy(l->reply_buf, d + 3, l->reply_len);
    l->reply_ready = true;
}
static void on_event(uint16_t handle, const uint8_t *d, uint16_t len, void *user) { (void)handle; (void)d; (void)len; (void)user; }

int lorax_cmd(lorax_t *l, uint8_t op, const uint8_t *body, uint16_t blen, int resends) {
    uint8_t f[3 + 250];
    if (blen > sizeof f - 3 || 3 + blen + 3 > l->gatt->mtu) return -EMSGSIZE;
    for (int attempt = 0; attempt <= resends; attempt++) {
        uint16_t seq = l->seq++;
        f[0] = seq & 0xFF; f[1] = seq >> 8; f[2] = op;
        if (blen) memcpy(f + 3, body, blen);
        l->reply_ready = false;
        if (attempt) l->n_resends++;
        int r = gatt_write_cmd(l->gatt, l->cmd_char->value_handle, f, 3 + blen);
        if (r < 0) return r;
        uint64_t end = hci_clock_ms() + REPLY_MS;
        while (hci_clock_ms() < end) {
            r = gatt_process_notifications(l->gatt, (int)(end - hci_clock_ms()));
            if (r < 0) return r;
            if (l->reply_ready && l->reply_seq == seq) return l->reply_status ? LORAX_ERR(l->reply_status) : 0;
            l->reply_ready = l->reply_ready && l->reply_seq == seq;      /* a late reply to an older one: drop it */
        }
    }
    return -ETIMEDOUT;
}

static void add_char(gatt_service_t *svc, const char *uuid, uint16_t value, uint16_t cccd, uint8_t props) {
    if (!value) return;
    gatt_char_t *ch = &svc->chars[svc->char_count++];
    memset(ch, 0, sizeof *ch);
    ch->uuid = uuid128_from_str(uuid); ch->value_handle = value; ch->decl_handle = value - 1; ch->cccd_handle = cccd;
    ch->properties = props;
}

static int init_once(lorax_t *l, gatt_client_t *g, lorax_handles_t *cache, bool use_cache) {
    memset(l, 0, sizeof *l);
    l->gatt = g; l->max_payload = 125;
    uuid128_t s = uuid128_from_str(LORAX_SVC_UUID), c = uuid128_from_str(LORAX_CMD_UUID),
              r = uuid128_from_str(LORAX_REPLY_UUID), e = uuid128_from_str(LORAX_EVENT_UUID), v = uuid128_from_str(LORAX_VER_UUID);
    gatt_service_t *svc;
    if (use_cache) {
        g->service_count = 1; svc = &g->services[0];
        memset(svc, 0, sizeof *svc); svc->uuid = s;
        add_char(svc, LORAX_CMD_UUID, cache->cmd, 0, GATT_PROP_WRITE_NO_RSP);
        add_char(svc, LORAX_REPLY_UUID, cache->reply, cache->reply_cccd, GATT_PROP_NOTIFY);
        add_char(svc, LORAX_EVENT_UUID, cache->event, cache->event_cccd, GATT_PROP_NOTIFY);
        add_char(svc, LORAX_VER_UUID, cache->ver, 0, GATT_PROP_READ);
    } else if (!(svc = gatt_discover_service(g, &s))) return -ENOENT;
    l->cmd_char = gatt_find_char(svc, &c); l->reply_char = gatt_find_char(svc, &r);
    l->event_char = gatt_find_char(svc, &e); l->ver_char = gatt_find_char(svc, &v);
    if (!l->cmd_char || !l->reply_char) { LOG("command / reply characteristics missing\n"); return -ENOENT; }
    if (l->ver_char) {                                                   /* PuffcoBLE's "bonding trigger" */
        uint8_t b[8]; uint16_t n = 0;
        int rr = gatt_read(g, l->ver_char->value_handle, b, sizeof b, &n);
        if (GATT_NEEDS_PAIRING(rr)) return rr;
        if (rr == 0 && n >= 1) LOG("protocol version %u\n", n >= 2 ? b[0] | (b[1] << 8) : b[0]);
    }
    int rr = gatt_subscribe_notify(g, l->reply_char, on_reply, l);
    if (rr < 0) { LOG("can't subscribe to replies (%d)\n", rr); return rr; }
    if (l->event_char) gatt_subscribe_notify(g, l->event_char, on_event, l);
    if (!use_cache && cache) {
        cache->cmd = l->cmd_char->value_handle; cache->reply = l->reply_char->value_handle;
        cache->reply_cccd = l->reply_char->cccd_handle;
        cache->event = l->event_char ? l->event_char->value_handle : 0; cache->event_cccd = l->event_char ? l->event_char->cccd_handle : 0;
        cache->ver = l->ver_char ? l->ver_char->value_handle : 0;
    }
    return 0;
}

int lorax_init(lorax_t *l, gatt_client_t *g, lorax_handles_t *cache) {
    if (cache && cache->cmd && cache->reply && cache->reply_cccd) {
        int r = init_once(l, g, cache, true);
        if (r == 0 || GATT_NEEDS_PAIRING(r) || r == -ENOTCONN) return r;
        LOG("cached handles didn't work (%d): discovering\n", r);         /* a firmware update moved them */
        memset(cache, 0, sizeof *cache);
    }
    return init_once(l, g, cache, false);
}

int lorax_authenticate(lorax_t *l) {
    int r = lorax_cmd(l, LRX_OP_GET_ACCESS_SEED, NULL, 0, 3);
    if (r < 0) { LOG("GetAccessSeed: %d\n", r); return r; }
    if (l->reply_len < 16) { LOG("seed too short (%u)\n", l->reply_len); return -EPROTO; }
    uint8_t in[32], hash[32];
    memcpy(in, LORAX_KEY, 16); memcpy(in + 16, l->reply_buf, 16);
    sha256(in, 32, hash);
    r = lorax_cmd(l, LRX_OP_UNLOCK_ACCESS, hash, 16, 3);
    if (r < 0) { LOG("UnlockAccess: %d\n", r); return r; }
    l->authenticated = true;
    if (lorax_cmd(l, LRX_OP_GET_LIMITS, NULL, 0, 1) == 0 && l->reply_len >= 2) {
        uint16_t p = l->reply_buf[0] | (l->reply_buf[1] << 8);
        if (p >= 16 && p < 250) l->max_payload = p;
    }
    LOG("unlocked (max payload %u)\n", l->max_payload);
    return 0;
}

static int read_at(lorax_t *l, const char *path, uint16_t off, uint8_t *buf, uint16_t max, uint16_t *got) {
    uint8_t b[4 + 120]; int pl = (int)strlen(path);
    if (pl > 120) return -ENAMETOOLONG;
    if (max > l->max_payload) max = l->max_payload;
    b[0] = off & 0xFF; b[1] = off >> 8; b[2] = max & 0xFF; b[3] = max >> 8; memcpy(b + 4, path, pl);
    int r = lorax_cmd(l, LRX_OP_READ_SHORT, b, 4 + pl, 3);
    if (r < 0) return r;
    uint16_t n = l->reply_len < max ? l->reply_len : max;
    memcpy(buf, l->reply_buf, n); *got = n;
    return 0;
}
int lorax_read(lorax_t *l, const char *path, uint8_t *buf, uint16_t max, uint16_t *got) { return read_at(l, path, 0, buf, max, got); }
int lorax_read_all(lorax_t *l, const char *path, uint8_t *buf, uint16_t max, uint16_t *got) {
    uint16_t have = 0;
    while (have < max) {
        uint16_t want = max - have, n = 0;
        if (want > l->max_payload) want = l->max_payload;
        int r = read_at(l, path, have, buf + have, want, &n);
        if (r < 0) { if (have) break; return r; }
        have += n;
        if (n < want || !n) break;                                       /* a short piece: the end */
    }
    *got = have;
    return 0;
}

int lorax_write_at(lorax_t *l, const char *path, uint16_t off, const uint8_t *data, uint16_t len, int resends) {
    uint8_t b[3 + 120 + 1 + 64]; int pl = (int)strlen(path);
    if (pl > 120 || len > 64) return -EMSGSIZE;
    b[0] = off & 0xFF; b[1] = off >> 8; b[2] = 0; memcpy(b + 3, path, pl); b[3 + pl] = 0; memcpy(b + 4 + pl, data, len);
    return lorax_cmd(l, LRX_OP_WRITE_SHORT, b, 4 + pl + len, resends);
}
int lorax_write(lorax_t *l, const char *path, const uint8_t *data, uint16_t len, int resends) {
    return lorax_write_at(l, path, 0, data, len, resends);
}

int lorax_read_f32(lorax_t *l, const char *path, float *out) {
    uint8_t b[4]; uint16_t n;
    int r = lorax_read(l, path, b, 4, &n);
    if (r < 0) return r;
    if (n < 4) return -EPROTO;
    memcpy(out, b, 4);                                                    /* little-endian IEEE-754, like the PS5 */
    return 0;
}
int lorax_read_u8(lorax_t *l, const char *path, uint8_t *out) {
    uint8_t b[4]; uint16_t n;
    int r = lorax_read(l, path, b, 1, &n);
    if (r < 0) return r;
    if (n < 1) return -EPROTO;
    *out = b[0];
    return 0;
}
int lorax_read_str(lorax_t *l, const char *path, char *out, int max) {
    uint8_t b[128]; uint16_t n;
    int r = lorax_read(l, path, b, sizeof b - 1, &n);
    if (r < 0) return r;
    int k = 0;
    for (int i = 0; i < n && k < max - 1; i++) {
        if (b[i] == 0) break;
        out[k++] = (b[i] >= 0x20 && b[i] != '~') ? (char)b[i] : ' ';      /* '~' breaks the phone's text codes */
    }
    out[k] = 0;
    while (k > 0 && out[k - 1] == ' ') out[--k] = 0;
    return 0;
}
int lorax_write_u8(lorax_t *l, const char *path, uint8_t v) { return lorax_write(l, path, &v, 1, 3); }

/* ---- the device ---- */
/* A battery percentage from 4 raw bytes, the way firmwares send it: float32 percent, float32 0..1, or an int32 percent
   (x1, x10 or x100). -1 if none of those gives 0..100. */
static float battery_pct(const uint8_t *b, uint16_t n) {
    if (n == 0) return -1;
    float v = -1;
    if (n >= 4) {
        float f; int32_t i; memcpy(&f, b, 4); memcpy(&i, b, 4);
        if (f == f && f != 0 && (f > 1e-6f || f < -1e-6f) && f > -1e6f && f < 1e6f) v = (f > 0 && f <= 1.0f) ? f * 100 : f;
        else if (f == 0) v = 0;
        else if (i >= 0 && i <= 100) v = i;
        else if (i > 100 && i <= 1000) v = i / 10.0f;
        else if (i > 1000 && i <= 10000) v = i / 100.0f;
    } else v = n >= 2 ? (float)(b[0] | b[1] << 8) : b[0];
    return v >= 0 && v <= 100.5f ? (v > 100 ? 100 : v) : -1;
}
/* lifetime dabs: float32 or u32, as firmwares send it */
static int read_dabs(lorax_t *l, uint32_t *out) {
    static const char *paths[] = { PATH_DABS, PATH_DABS_ALT };
    int last = -EIO;
    for (int k = 0; k < 2; k++) {
        uint8_t b[12] = { 0 }; uint16_t n = 0;
        int r = lorax_read(l, paths[k], b, sizeof b, &n);
        if (r == -ENOTCONN) return r;
        if (r != 0 || n < 2) { last = r ? r : -EINVAL; continue; }
        if (n >= 4) {
            float f; uint32_t u; memcpy(&f, b, 4); memcpy(&u, b, 4);
            if (f == f && f >= 1.0f && f < 5e6f) { *out = (uint32_t)(f + 0.5f); return 0; }
            if (u < 5000000) { *out = u; return 0; }
        } else { *out = b[0] | b[1] << 8; return 0; }
        last = -EINVAL;
    }
    return last;
}
static int read_battery(lorax_t *l, float *out) {
    static const char *paths[] = { PATH_BATTERY, PATH_BATTERY_CAP };
    int last = -EIO;
    for (int k = 0; k < 2; k++) {
        uint8_t b[4] = { 0 }; uint16_t n = 0;
        int r = lorax_read(l, paths[k], b, 4, &n);
        if (r == -ENOTCONN) return r;
        if (r != 0) { last = r; continue; }
        float v = battery_pct(b, n);
        static int logged;
        if (logged < 4) { logged++; fprintf(stderr, "[lorax] battery %s: %u bytes %02x %02x %02x %02x -> %.1f\n", paths[k], n, b[0], b[1], b[2], b[3], v); }
        if (v >= 0) { *out = v; return 0; }
        last = -EINVAL;
    }
    return last;
}
/* CBOR, just enough of it: the text key "color", then a byte string of RGB triples, a "#rrggbb" text, or an array of
   either (the first one counts) */
static int cbor_len(const uint8_t *b, int n, int *j, int *len) {
    if (*j >= n) return -1;
    int info = b[*j] & 31; (*j)++;
    if (info < 24) *len = info;
    else if (info == 24 && *j < n) *len = b[(*j)++];
    else if (info == 25 && *j + 1 < n) { *len = b[*j] << 8 | b[*j + 1]; *j += 2; }
    else return -1;
    return 0;
}
static int hexv(int c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }
static int color_item(const uint8_t *b, int n, int j, uint8_t rgb[3], int depth) {
    if (j >= n || depth > 2) return -1;
    int major = b[j] >> 5, len;
    if (cbor_len(b, n, &j, &len)) return -1;
    if (major == 2 && len >= 3 && j + 3 <= n) { memcpy(rgb, b + j, 3); return 0; }
    if (major == 3 && len == 7 && j + 7 <= n && b[j] == '#') {
        for (int k = 0; k < 3; k++) {
            int hi = hexv(b[j + 1 + 2 * k]), lo = hexv(b[j + 2 + 2 * k]);
            if (hi < 0 || lo < 0) return -1;
            rgb[k] = (uint8_t)(hi << 4 | lo);
        }
        return 0;
    }
    if (major == 4 && len > 0) return color_item(b, n, j, rgb, depth + 1);
    return -1;
}
/* Newer firmware (seen on a Peak Pro, 2026-12-16) keeps a profile's colour as the lantern's 8 raw bytes, not CBOR:
   r g b 0 anim 0 0 0 (e.g. e9 16 16 00 01 00 00 00) */
static int color_raw(int n) { return n >= 3 && n <= 16; }
int puffco_color_from_cbor(const uint8_t *b, int n, uint8_t rgb[3]) {
    for (int i = 0; i + 6 <= n; i++)
        if (b[i] == 0x65 && !memcmp(b + i + 1, "color", 5) && color_item(b, n, i + 6, rgb, 0) == 0) return 0;
    if (color_raw(n)) { memcpy(rgb, b, 3); return 0; }
    return -1;
}
static int patch_item(uint8_t *b, int n, int j, const uint8_t rgb[3], int depth) {
    if (j >= n || depth > 2) return 0;
    int major = b[j] >> 5, len, cnt = 0;
    if (cbor_len(b, n, &j, &len)) return 0;
    if (major == 2 && len >= 3 && j + len <= n) {
        for (int k = 0; k + 3 <= len; k += 3) { memcpy(b + j + k, rgb, 3); cnt++; }
        return cnt;
    }
    if (major == 3 && len == 7 && j + 7 <= n && b[j] == '#') {
        static const char hx[] = "0123456789abcdef";
        for (int k = 0; k < 3; k++) { b[j + 1 + 2 * k] = (uint8_t)hx[rgb[k] >> 4]; b[j + 2 + 2 * k] = (uint8_t)hx[rgb[k] & 15]; }
        return 1;
    }
    if (major == 4) {                                       /* each element: a text or byte string */
        for (int e = 0; e < len && j < n; e++) {
            int m2 = b[j] >> 5, l2, jj = j;
            if (m2 != 2 && m2 != 3) break;
            cnt += patch_item(b, n, j, rgb, depth + 1);
            if (cbor_len(b, n, &jj, &l2)) break;
            j = jj + l2;
        }
    }
    return cnt;
}
int puffco_color_patch(uint8_t *b, int n, const uint8_t rgb[3]) {
    int cnt = 0;
    for (int i = 0; i + 6 <= n; i++)
        if (b[i] == 0x65 && !memcmp(b + i + 1, "color", 5)) cnt += patch_item(b, n, i + 6, rgb, 0);
    if (!cnt && color_raw(n)) { memcpy(b, rgb, 3); cnt = 1; }   /* the raw form: r g b first */
    return cnt;
}

static int read_color(lorax_t *l, uint8_t rgb[3]) {
    uint8_t b[384]; uint16_t n = 0;
    int r = lorax_read_all(l, PATH_PROFILE_COLOR, b, sizeof b, &n);
    if (r < 0) return r;
    if (puffco_color_from_cbor(b, n, rgb)) {
        static int logged;
        if (logged++ < 2) { fprintf(stderr, "profile colour: no colour in %u bytes:", n); for (int i = 0; i < n && i < 48; i++) fprintf(stderr, " %02x", b[i]); fprintf(stderr, "\n"); }
        return -EPROTO;
    }
    return 0;
}

int (*puffco_yield)(void);
int puffco_read_state(lorax_t *l, puffco_state_t *s, bool full) {
    unsigned ok = 0; int last = 0;
#define TRY(bit, call) do { if (puffco_yield && puffco_yield()) { s->ok = ok; return -EINTR; } \
                            int _r = (call); if (_r == 0) ok |= (bit); else { last = _r; if (_r == -ENOTCONN) return _r; } } while (0)
    TRY(PF_STATE, lorax_read_u8(l, PATH_STATE, &s->state));
    TRY(PF_TEMP, lorax_read_f32(l, PATH_HEATER_TEMP, &s->temp_c));
    if (full || s->state == PUFFCO_ST_PREHEAT || s->state == PUFFCO_ST_ACTIVE)
        { int _t = lorax_read_f32(l, PATH_HEATER_TARGET, &s->target_c);
          if (_t != 0 && _t != -ENOTCONN) _t = lorax_read_f32(l, PATH_HEATER_TTAG, &s->target_c);
          TRY(PF_TARGET, _t); }
    if (full) {
        TRY(PF_BATTERY, read_battery(l, &s->battery));
        TRY(PF_CHARGE, lorax_read_u8(l, PATH_CHARGE_STATE, &s->charge));
        TRY(PF_PROFILE, lorax_read_u8(l, PATH_PROFILE, &s->profile));
        TRY(PF_PROF_TEMP, lorax_read_f32(l, PATH_PROFILE_TEMP, &s->prof_temp_c));
        TRY(PF_PROF_TIME, lorax_read_f32(l, PATH_PROFILE_TIME, &s->prof_time_s));
        TRY(PF_PROF_NAME, lorax_read_str(l, PATH_PROFILE_NAME, s->prof_name, sizeof s->prof_name));
        TRY(PF_STEALTH, lorax_read_u8(l, PATH_STEALTH, &s->stealth));
        TRY(PF_CHAMBER, lorax_read_u8(l, PATH_CHAMBER, &s->chamber));
        TRY(PF_DABS, read_dabs(l, &s->dabs));
        TRY(PF_COLOR, read_color(l, s->color));
        TRY(PF_DABS_LEFT, lorax_read_f32(l, PATH_DABS_LEFT, &s->dabs_left));
        TRY(PF_DPD, lorax_read_f32(l, PATH_DABS_PER_DAY, &s->dabs_per_day));
        if (puffco_yield && puffco_yield()) { s->ok = ok; return -EINTR; }
        { uint8_t c[8]; uint16_t n = 0; int r = lorax_read(l, PATH_LANTERN_COLOR, c, 8, &n);
          if (r == 0 && n >= 5) { memcpy(s->lantern, c, 3); s->lantern_anim = c[4]; ok |= PF_LANTERN; } else if (r == -ENOTCONN) return r; }
        uint8_t b[4]; uint16_t n = 0;
        int r = lorax_read(l, PATH_BRIGHTNESS, b, 4, &n);
        if (r == 0 && n == 4) { memcpy(s->bright, b, 4); ok |= PF_BRIGHT; } else if (r == -ENOTCONN) return r;
    }
#undef TRY
    s->ok = ok;
    return ok ? 0 : (last ? last : -EIO);
}

int puffco_mode(lorax_t *l, uint8_t mc) {
    return lorax_write(l, PATH_MODE_CMD, &mc, 1, mc == PUFFCO_MC_HEAT_BOOST ? 0 : 3);
}
int puffco_set_profile(lorax_t *l, int i) { return i < 0 || i > 3 ? -EINVAL : lorax_write_u8(l, PATH_PROFILE, (uint8_t)i); }
int puffco_set_stealth(lorax_t *l, bool on) { return lorax_write_u8(l, PATH_STEALTH, on ? 1 : 0); }
int puffco_set_lantern(lorax_t *l, bool on) { return lorax_write_u8(l, PATH_LANTERN_CMD, on ? 1 : 0); }
int puffco_set_lantern_color(lorax_t *l, const uint8_t rgb[3], uint8_t anim) {
    uint8_t b[8] = { rgb[0], rgb[1], rgb[2], 0, anim, 0, 0, 0 };
    return lorax_write(l, PATH_LANTERN_COLOR, b, 8, 3);
}
int puffco_set_brightness(lorax_t *l, const uint8_t b[4]) { return lorax_write(l, PATH_BRIGHTNESS, b, 4, 3); }

/* ---- the saved heat profiles ---- */
static void hc_path(char *out, int slot, const char *leaf) { snprintf(out, 32, "/u/app/hc/%d/%s", slot, leaf); }

int puffco_read_profile(lorax_t *l, int slot, puffco_profile_t *p) {
    char path[32]; int r, last = 0;
    memset(p, 0, sizeof *p);
    if (slot < 0 || slot >= PUFFCO_PROFILES) return -EINVAL;
#define HP(bit, call) do { r = (call); if (r == 0) p->ok |= (bit); else { last = r; if (r == -ENOTCONN) return r; } } while (0)
    hc_path(path, slot, "name"); HP(HP_NAME, lorax_read_str(l, path, p->name, sizeof p->name));
    hc_path(path, slot, "temp"); HP(HP_TEMP, lorax_read_f32(l, path, &p->temp_c));
    hc_path(path, slot, "time"); HP(HP_TIME, lorax_read_f32(l, path, &p->time_s));
    hc_path(path, slot, "intn"); HP(HP_VAPOR, lorax_read_f32(l, path, &p->vapor));
    hc_path(path, slot, "colr");
    r = lorax_read_all(l, path, p->colr, sizeof p->colr, &p->colr_len);
    if (r == -ENOTCONN) return r;
    if (r == 0 && puffco_color_from_cbor(p->colr, p->colr_len, p->rgb) == 0) p->ok |= HP_COLOR;
#undef HP
    return p->ok ? 0 : (last ? last : -EIO);
}

int puffco_write_profile(lorax_t *l, int slot, const puffco_profile_t *p, unsigned what, int selected) {
    char path[32]; int r;
    if (slot < 0 || slot >= PUFFCO_PROFILES) return -EINVAL;
    if (what & HP_NAME) {
        uint8_t b[PUFFCO_NAME_MAX + 1]; size_t n = strnlen(p->name, PUFFCO_NAME_MAX);
        memcpy(b, p->name, n); b[n] = 0;
        hc_path(path, slot, "name"); if ((r = lorax_write(l, path, b, (uint16_t)(n + 1), 3))) return r;
    }
    if (what & HP_TEMP) {
        float f = p->temp_c, lo = (PUFFCO_TEMP_MIN_F - 32) / 1.8f, hi = (PUFFCO_TEMP_MAX_F - 32) / 1.8f;
        if (f < lo || f > hi) return -ERANGE;
        hc_path(path, slot, "temp"); if ((r = lorax_write(l, path, (const uint8_t *)&f, 4, 3))) return r;
    }
    if (what & HP_TIME) {
        float f = p->time_s;
        if (f < PUFFCO_TIME_MIN_S || f > PUFFCO_TIME_MAX_S) return -ERANGE;
        hc_path(path, slot, "time"); if ((r = lorax_write(l, path, (const uint8_t *)&f, 4, 3))) return r;
    }
    if (what & HP_VAPOR) {
        float f = p->vapor;
        if (f != 0.0f && f != 0.5f && f != 1.0f && f != 1.5f) return -ERANGE;
        hc_path(path, slot, "intn"); if ((r = lorax_write(l, path, (const uint8_t *)&f, 4, 3))) return r;
    }
    if (what & HP_COLOR) {
        uint8_t b[sizeof p->colr]; uint16_t n = p->colr_len;
        if (!n || n > sizeof b) return -EINVAL;
        memcpy(b, p->colr, n);
        if (!puffco_color_patch(b, n, p->rgb)) return -EPROTO;
        hc_path(path, slot, "colr");
        for (uint16_t off = 0; off < n; off += 64) {
            uint16_t k = n - off < 64 ? n - off : 64;
            if ((r = lorax_write_at(l, path, off, b + off, k, 3))) return r;
        }
    }
    if (selected) return lorax_write_u8(l, PATH_PROFILE, (uint8_t)slot);   /* reload the working copy */
    return 0;
}
