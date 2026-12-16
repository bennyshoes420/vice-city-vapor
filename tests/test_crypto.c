// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 bennyshoes420 (Vice City Vapor: https://github.com/bennyshoes420/vice-city-vapor)
/* Known-answer tests: AES-128 (FIPS-197 C.1) and SMP c1 / s1 (Bluetooth Core spec Vol 3 Part H 2.2.3, 2.2.4). */
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include "aes128.h"
#include "smp.h"

static void hex(const char *s, uint8_t *o, int n) { for (int i = 0; i < n; i++) sscanf(s + 2 * i, "%2hhx", &o[i]); }
static void le(const char *s, uint8_t *o, int n) { uint8_t b[32]; hex(s, b, n); for (int i = 0; i < n; i++) o[i] = b[n - 1 - i]; }
static int check(const char *what, const uint8_t *got, const uint8_t *want, int n) {
    int ok = !memcmp(got, want, n);
    printf("%-34s %s\n", what, ok ? "ok" : "FAILED");
    return ok;
}
int main(void) {
    int ok = 1; uint8_t k[16], in[16], out[16], want[16];
    hex("000102030405060708090a0b0c0d0e0f", k, 16); hex("00112233445566778899aabbccddeeff", in, 16);
    hex("69c4e0d86a7b0430d8cdb78070b4c55a", want, 16);
    aes128_encrypt(k, in, out); ok &= check("AES-128 FIPS-197 C.1", out, want, 16);
    /* c1: k = 0, r = 5783D52156AD6F0E6388274EC6702EE0, pres = 05000800000302, preq = 07071000000101, iat 1, rat 0,
       ia = A1A2A3A4A5A6, ra = B1B2B3B4B5B6 -> 1e1e3fef878988ead2a74dc5bef13b86 (values written most significant first) */
    uint8_t r[16], preq[7], pres[7], ia[6], ra[6];
    memset(k, 0, 16); le("5783D52156AD6F0E6388274EC6702EE0", r, 16);
    le("07071000000101", preq, 7); le("05000800000302", pres, 7); le("A1A2A3A4A5A6", ia, 6); le("B1B2B3B4B5B6", ra, 6);
    le("1e1e3fef878988ead2a74dc5bef13b86", want, 16);
    smp_c1(k, r, preq, pres, 1, ia, 0, ra, out); ok &= check("SMP c1 (Core spec example)", out, want, 16);
    /* s1: k = 0, r1 = 000F0E0D0C0B0A091122334455667788, r2 = 010203040506070899AABBCCDDEEFF00
       -> 9a1fe1f0e8b0f49b5b4216ae796da062 */
    uint8_t r1[16], r2[16];
    le("000F0E0D0C0B0A091122334455667788", r1, 16); le("010203040506070899AABBCCDDEEFF00", r2, 16);
    le("9a1fe1f0e8b0f49b5b4216ae796da062", want, 16);
    smp_s1(k, r1, r2, out); ok &= check("SMP s1 (Core spec example)", out, want, 16);
    printf(ok ? "all crypto tests passed\n" : "CRYPTO TESTS FAILED\n");
    return ok ? 0 : 1;
}
