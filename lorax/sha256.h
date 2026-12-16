/*
 * sha256.h — Minimal SHA-256 for Lorax authentication
 *
 * No external dependencies — suitable for PS5 payload environment.
 */

#ifndef SHA256_H
#define SHA256_H

#include <stdint.h>
#include <stddef.h>

void sha256(const uint8_t *data, size_t len, uint8_t out[32]);

#endif /* SHA256_H */
