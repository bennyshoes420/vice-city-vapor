#ifndef PUFFCO_AES128_H
#define PUFFCO_AES128_H
#include <stdint.h>
/* AES-128, one block. Bytes in FIPS-197 order (key[0] and in[0] first). */
void aes128_encrypt(const uint8_t key[16], const uint8_t in[16], uint8_t out[16]);
#endif
