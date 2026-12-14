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

int lorax_read(lorax_t *l, const char *path, uint8_t *buf, uint16_t max, uint16_t *got) {
    uint8_t b[4 + 120]; int pl = (int)strlen(path);
    if (pl > 120) return -ENAMETOOLONG;
    if (max > l->max_payload) max = l->max_payload;
    b[0] = 0; b[1] = 0; b[2] = max & 0xFF; b[3] = max >> 8; memcpy(b + 4, path, pl);
    int r = lorax_cmd(l, LRX_OP_READ_SHORT, b, 4 + pl, 3);
    if (r < 0) return r;
    uint16_t n = l->reply_len < max ? l->reply_len : max;
    memcpy(buf, l->reply_buf, n); *got = n;
    return 0;
}

int lorax_write(lorax_t *l, const char *path, const uint8_t *data, uint16_t len, int resends) {
    uint8_t b[3 + 120 + 1 + 64]; int pl = (int)strlen(path);
    if (pl > 120 || len > 64) return -EMSGSIZE;
    b[0] = 0; b[1] = 0; b[2] = 0; memcpy(b + 3, path, pl); b[3 + pl] = 0; memcpy(b + 4 + pl, data, len);
    return lorax_cmd(l, LRX_OP_WRITE_SHORT, b, 4 + pl + len, resends);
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
int puffco_read_state(lorax_t *l, puffco_state_t *s, bool full) {
    unsigned ok = 0; int last = 0;
#define TRY(bit, call) do { int _r = (call); if (_r == 0) ok |= (bit); else { last = _r; if (_r == -ENOTCONN) return _r; } } while (0)
    TRY(PF_STATE, lorax_read_u8(l, PATH_STATE, &s->state));
    TRY(PF_TEMP, lorax_read_f32(l, PATH_HEATER_TEMP, &s->temp_c));
    if (full || s->state == PUFFCO_ST_PREHEAT || s->state == PUFFCO_ST_ACTIVE)
        TRY(PF_TARGET, lorax_read_f32(l, PATH_HEATER_TARGET, &s->target_c));
    if (full) {
        TRY(PF_BATTERY, lorax_read_f32(l, PATH_BATTERY, &s->battery));
        TRY(PF_CHARGE, lorax_read_u8(l, PATH_CHARGE_STATE, &s->charge));
        TRY(PF_PROFILE, lorax_read_u8(l, PATH_PROFILE, &s->profile));
        TRY(PF_PROF_TEMP, lorax_read_f32(l, PATH_PROFILE_TEMP, &s->prof_temp_c));
        TRY(PF_PROF_TIME, lorax_read_f32(l, PATH_PROFILE_TIME, &s->prof_time_s));
        TRY(PF_PROF_NAME, lorax_read_str(l, PATH_PROFILE_NAME, s->prof_name, sizeof s->prof_name));
        TRY(PF_STEALTH, lorax_read_u8(l, PATH_STEALTH, &s->stealth));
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
int puffco_set_brightness(lorax_t *l, const uint8_t b[4]) { return lorax_write(l, PATH_BRIGHTNESS, b, 4, 3); }
