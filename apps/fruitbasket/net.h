// net.h - one HTTP(S) GET into memory.
#pragma once
#include <stddef.h>
#include <stdint.h>

#define NET_AGENT "0.1"
enum { NET_ESETUP = -1, NET_ECONNECT = -2, NET_ETOOBIG = -3 };
// 0: *out (malloc'd, the caller frees) holds *n bytes. > 0: the HTTP status (not 200). < 0: NET_E*.
// got: bytes so far (progress), may be NULL. max: the largest body accepted.
extern char net_why[96];   // the last failure's library codes (for the log)
int net_get(const char *url, uint8_t **out, size_t *n, size_t max, volatile uint32_t *got);
