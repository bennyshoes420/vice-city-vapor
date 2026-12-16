// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 bennyshoes420 (Vice City Vapor: https://github.com/bennyshoes420/vice-city-vapor)
/*
 * smp.c - LE legacy pairing, Just Works, as the central:
 *   Pairing Request -> Response, Confirm <-> Confirm, Random <-> Random (check the device's confirm),
 *   STK = s1(0, Srand, Mrand) -> LE Start Encryption, then the device distributes its LTK / EDIV / Rand.
 * SMP PDUs can be stolen by the kernel too: each step waits a while and resends our PDU once; the device answers
 * the same PDU again or fails the pairing, and we start over (the app retries the whole connection).
 */
#include "smp.h"
#include "aes128.h"
#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <stdlib.h>
#include <time.h>

#define LOG(...) fprintf(stderr, "[smp] " __VA_ARGS__)

enum { PAIR_REQ = 0x01, PAIR_RSP, PAIR_CONFIRM, PAIR_RANDOM, PAIR_FAILED, ENC_INFO, MASTER_ID, ID_INFO, ID_ADDR_INFO,
       SIGN_INFO, SECURITY_REQ };
#define SMP_STEP_MS 3000

const char *smp_reason(int r) {
    static const char *names[] = { "?", "passkey entry failed", "OOB not available", "authentication requirements",
        "confirm value failed", "pairing not supported", "encryption key size", "command not supported",
        "unspecified reason", "repeated attempts", "invalid parameters", "DHKey check failed",
        "numeric comparison failed", "BR/EDR pairing in progress", "cross-transport key not allowed" };
    return r > 0 && r < (int)(sizeof names / sizeof names[0]) ? names[r] : "?";
}

static void rev(uint8_t *d, const uint8_t *s, int n) { for (int i = 0; i < n; i++) d[i] = s[n - 1 - i]; }

void smp_e(const uint8_t k[16], const uint8_t in[16], uint8_t out[16]) {   /* e() with little-endian values */
    uint8_t kb[16], ib[16], ob[16];
    rev(kb, k, 16); rev(ib, in, 16);
    aes128_encrypt(kb, ib, ob);
    rev(out, ob, 16);
}

void smp_c1(const uint8_t k[16], const uint8_t r[16], const uint8_t preq[7], const uint8_t pres[7],
            uint8_t iat, const uint8_t ia[6], uint8_t rat, const uint8_t ra[6], uint8_t out[16]) {
    uint8_t p1[16], p2[16], t[16];
    /* p1 = pres || preq || rat' || iat' (most significant first) -> little-endian: iat', rat', preq, pres */
    p1[0] = iat; p1[1] = rat; memcpy(p1 + 2, preq, 7); memcpy(p1 + 9, pres, 7);
    /* p2 = padding || ia || ra -> little-endian: ra, ia, 4 zero bytes */
    memcpy(p2, ra, 6); memcpy(p2 + 6, ia, 6); memset(p2 + 12, 0, 4);
    for (int i = 0; i < 16; i++) t[i] = r[i] ^ p1[i];
    smp_e(k, t, t);
    for (int i = 0; i < 16; i++) t[i] ^= p2[i];
    smp_e(k, t, out);
}

void smp_s1(const uint8_t k[16], const uint8_t r1[16], const uint8_t r2[16], uint8_t out[16]) {
    uint8_t r[16];                                       /* r' = r1' || r2': the low 64 bits of each, r1 on top */
    memcpy(r, r2, 8); memcpy(r + 8, r1, 8);
    smp_e(k, r, out);
}

static void random_bytes(uint8_t *b, int n) {
#if defined(__FreeBSD__) || defined(__PROSPERO__) || defined(__APPLE__)
    arc4random_buf(b, n);                                                /* the console */
#else
    static uint64_t s;                                                   /* tests on a PC: its own generator, so the
                                                                            simulator's rand() stays reproducible */
    if (!s) s = 0x9E3779B97F4A7C15ull ^ (uint64_t)time(NULL) ^ ((uint64_t)clock() << 32);
    for (int i = 0; i < n; i++) { s ^= s << 13; s ^= s >> 7; s ^= s << 17; b[i] = (uint8_t)(s >> 24); }
#endif
}

typedef struct { hci_state_t *h; ble_conn_t *c; smp_other_cb other; void *user; } ctx_t;

static int send_smp(ctx_t *x, const uint8_t *pdu, int len) {
    return hci_send_acl(x->h, x->c->handle, L2CAP_CID_SMP, pdu, (uint16_t)len);
}

/* The next SMP PDU with one of the wanted codes (bit mask), or Pairing Failed. Others are passed on / dropped. */
static int recv_smp(ctx_t *x, unsigned want, uint8_t *pdu, int timeout_ms) {
    uint64_t end = hci_clock_ms() + timeout_ms;
    for (;;) {
        uint64_t now = hci_clock_ms();
        if (now >= end) return -ETIMEDOUT;
        if (!ble_link_up(x->h, x->c)) return -ENOTCONN;
        uint16_t handle, cid, len = 64; uint8_t d[HCI_MAX_PDU];
        len = sizeof d;
        if (hci_recv_acl(x->h, &handle, &cid, d, &len, (int)(end - now)) < 0) continue;
        if (handle != x->c->handle) continue;
        if (cid != L2CAP_CID_SMP) { if (x->other) x->other(cid, d, len, x->user); continue; }
        if (len < 1) continue;
        if (d[0] == PAIR_FAILED) { LOG("the device failed the pairing: %s\n", smp_reason(len > 1 ? d[1] : 0)); return -(len > 1 ? d[1] : 8); }
        if (d[0] < 32 && (want & (1u << d[0]))) { memcpy(pdu, d, len < 64 ? len : 64); return len; }
    }
}

/* send ours, wait for the answer; resend once if it doesn't come (ours or its answer was stolen) */
static int exchange(ctx_t *x, const uint8_t *out, int out_len, unsigned want, uint8_t *in) {
    for (int attempt = 0; attempt < 3; attempt++) {
        int r = send_smp(x, out, out_len);
        if (r < 0) return r;
        r = recv_smp(x, want, in, SMP_STEP_MS);
        if (r != -ETIMEDOUT) return r;
        LOG("no answer to 0x%02x, sending it again\n", out[0]);
    }
    return -ETIMEDOUT;
}

int smp_pair(hci_state_t *h, ble_conn_t *c, smp_keys_t *keys, smp_other_cb other, void *user) {
    ctx_t x = { h, c, other, user };
    memset(keys, 0, sizeof *keys);
    /* IO NoInputNoOutput, no OOB, bonding (no MITM, no SC), 16-byte keys; like a phone, we give our identity and it
       gives its LTK and identity (a Peak Pro answered our old "we give nothing" by staying in pairing mode) */
    uint8_t preq[7] = { PAIR_REQ, 0x03, 0x00, 0x01, 16, 0x02, 0x03 }, pres[64], pdu[64];
    int r = exchange(&x, preq, 7, 1u << PAIR_RSP, pres);
    if (r < 0) return r;
    if (r < 7) return -8;
    int key_size = pres[4] < 16 ? pres[4] : 16;
    if (key_size < 7) { uint8_t f[2] = { PAIR_FAILED, 0x06 }; send_smp(&x, f, 2); return -6; }
    LOG("pairing response: io %u, auth 0x%02x, key %d, it distributes 0x%02x, wants ours 0x%02x\n", pres[1], pres[3], key_size,
        pres[6], pres[5]);

    uint8_t tk[16] = { 0 }, mrand[16], mconfirm[16], sconfirm[16], srand[16], check[16], stk[16];
    random_bytes(mrand, 16);
    smp_c1(tk, mrand, preq, pres, BLE_ADDR_PUBLIC, h->own_addr.addr, c->peer_type, c->peer.addr, mconfirm);
    uint8_t conf[17] = { PAIR_CONFIRM }; memcpy(conf + 1, mconfirm, 16);
    r = exchange(&x, conf, 17, 1u << PAIR_CONFIRM, pdu);
    if (r < 0) return r;
    if (r < 17) return -8;
    memcpy(sconfirm, pdu + 1, 16);
    uint8_t rnd[17] = { PAIR_RANDOM }; memcpy(rnd + 1, mrand, 16);
    r = exchange(&x, rnd, 17, 1u << PAIR_RANDOM, pdu);
    if (r < 0) return r;
    if (r < 17) return -8;
    memcpy(srand, pdu + 1, 16);
    smp_c1(tk, srand, preq, pres, BLE_ADDR_PUBLIC, h->own_addr.addr, c->peer_type, c->peer.addr, check);
    if (memcmp(check, sconfirm, 16)) {
        LOG("the device's confirm value doesn't match\n");
        uint8_t f[2] = { PAIR_FAILED, 0x04 }; send_smp(&x, f, 2); return -4;
    }
    smp_s1(tk, srand, mrand, stk);
    memset(stk + key_size, 0, 16 - key_size);                            /* a shorter key: the top bytes are zero */
    uint8_t zero8[8] = { 0 };
    r = ble_encrypt(h, c, stk, 0, zero8, 2500);   /* 1 (event lost) is fine: the keys that follow prove it */
    if (r < 0) { LOG("encrypting with the STK failed (%d)\n", r); return r; }
    c->encrypted = true;
    keys->key_size = (uint8_t)key_size;

    /* key distribution, over the encrypted link: the device's keys first (Encryption Information + Master
       Identification = its LTK; Identity Information + Identity Address), then ours */
    bool need_ltk = pres[6] & 0x01, need_id = pres[6] & 0x02, need_sign = pres[6] & 0x04;
    if (need_ltk || need_id || need_sign) {
        unsigned want = (1u << ENC_INFO) | (1u << MASTER_ID) | (1u << ID_INFO) | (1u << ID_ADDR_INFO) | (1u << SIGN_INFO);
        bool got_enc = false, got_mid = false, got_irk = false, got_addr = false, got_sign = false;
        uint64_t end = hci_clock_ms() + 6000;
        while (!((!need_ltk || (got_enc && got_mid)) && (!need_id || (got_irk && got_addr)) && (!need_sign || got_sign))
               && hci_clock_ms() < end) {
            r = recv_smp(&x, want, pdu, (int)(end - hci_clock_ms()));
            if (r < 0) break;
            if (pdu[0] == ENC_INFO && r >= 17) { memcpy(keys->ltk, pdu + 1, 16); got_enc = true; }
            if (pdu[0] == MASTER_ID && r >= 11) { keys->ediv = pdu[1] | (pdu[2] << 8); memcpy(keys->rand, pdu + 3, 8); got_mid = true; }
            if (pdu[0] == ID_INFO && r >= 17) got_irk = true;
            if (pdu[0] == ID_ADDR_INFO && r >= 8) got_addr = true;
            if (pdu[0] == SIGN_INFO && r >= 17) got_sign = true;
        }
        keys->have_ltk = got_enc && got_mid;
        if (need_ltk && !keys->have_ltk) LOG("no long-term key received (lost?): next time pairs again\n");
        if (need_id && !(got_irk && got_addr)) LOG("its identity didn't arrive (lost?)\n");
    }
    if (pres[5] & 0x02) {                                  /* our identity: a fixed IRK (we never use a random address) */
        uint8_t ii[17] = { ID_INFO }, ia[8] = { ID_ADDR_INFO, BLE_ADDR_PUBLIC };
        for (int i = 0; i < 16; i++) ii[1 + i] = (uint8_t)(h->own_addr.addr[i % 6] ^ (0x5A + i * 0x1D));
        memcpy(ia + 2, h->own_addr.addr, 6);
        if (send_smp(&x, ii, 17) < 0 || send_smp(&x, ia, 8) < 0) LOG("sending our identity failed\n");
        else LOG("sent our identity\n");
    }
    LOG("paired%s\n", keys->have_ltk ? " and bonded" : "");
    return 0;
}
