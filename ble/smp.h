// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 bennyshoes420 (Vice City Vapor: https://github.com/bennyshoes420/vice-city-vapor)
/*
 * smp.h - LE Security Manager, central role: LE legacy pairing, "Just Works" (TK = 0), with bonding.
 * The Peak Pro needs an encrypted link before Lorax works (PuffcoBLE's "bonding trigger" read makes the OS pair).
 * Not done: LE Secure Connections (P-256). A device that insists on it fails with reason 0x03 / 0x05.
 */
#ifndef PUFFCO_SMP_H
#define PUFFCO_SMP_H
#include <stdint.h>
#include <stdbool.h>
#include "hci.h"

typedef struct {
    uint8_t  ltk[16];      /* little-endian, as distributed */
    uint8_t  rand[8];
    uint16_t ediv;
    uint8_t  key_size;
    bool     have_ltk;     /* the device gave us a long-term key: reconnect with ble_encrypt, no pairing */
} smp_keys_t;

/* other L2CAP traffic that arrives while pairing (ATT, say): passed here instead of being dropped */
typedef void (*smp_other_cb)(uint16_t cid, const uint8_t *data, uint16_t len, void *user);

/* 0 = paired and encrypted (keys->have_ltk if bonded), <0 = failed: -SMP reason (1..14), or -ETIMEDOUT / -ENOTCONN */
int  smp_pair(hci_state_t *h, ble_conn_t *c, smp_keys_t *keys, smp_other_cb other, void *user);
const char *smp_reason(int reason);

/* the toolbox (Core spec Vol 3 Part H 2.2.3 / 2.2.4), little-endian in and out; exposed for the tests */
void smp_e(const uint8_t k[16], const uint8_t in[16], uint8_t out[16]);
void smp_c1(const uint8_t k[16], const uint8_t r[16], const uint8_t preq[7], const uint8_t pres[7],
            uint8_t iat, const uint8_t ia[6], uint8_t rat, const uint8_t ra[6], uint8_t out[16]);
void smp_s1(const uint8_t k[16], const uint8_t r1[16], const uint8_t r2[16], uint8_t out[16]);
#endif
