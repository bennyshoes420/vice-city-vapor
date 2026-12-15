// Host-only contract tests for the production transfer slicer. No console calls.
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../sdk/runtime/copy_bounds.h"

#define CAP ((4u << 20) + 8192u)
#define REMOTE UINT64_C(0x100000000)
_Alignas(4096) static uint8_t remote_mem[CAP], local_mem[CAP];
struct transfer { uint64_t remote_start; uintptr_t local_start; size_t completed; int write, calls, fail_at; };

static int copy_piece(uint64_t remote, void *local, size_t length, void *context) {
    struct transfer *t = context;
    assert(length && length <= 4096);
    assert(remote == t->remote_start + t->completed);
    assert((uintptr_t)local == t->local_start + t->completed);
    assert(length <= 4096 - (remote & 4095));
    assert(length <= 4096 - ((uintptr_t)local & 4095));
    ++t->calls;
    if (t->calls == t->fail_at) return -71;
    assert(remote >= REMOTE && remote - REMOTE <= CAP - length);
    uint8_t *at = remote_mem + (size_t)(remote - REMOTE);
    if (t->write) memcpy(at, local, length);
    else memcpy(local, at, length);
    t->completed += length;
    return 0;
}

static void transfer_case(size_t length, size_t roff, size_t loff, int write, int fail_at) {
    assert(roff + length < CAP && loff + length < CAP);
    memset(remote_mem, 0xA5, sizeof remote_mem);
    memset(local_mem, 0xC3, sizeof local_mem);
    uint8_t *source = write ? local_mem + loff : remote_mem + roff;
    for (size_t i = 0; i < length; ++i) source[i] = (uint8_t)(i * 37u + (i >> 9));
    struct transfer t = { REMOTE + roff, (uintptr_t)(local_mem + loff), 0, write, 0, fail_at };
    int result = fb_copy_bounded(t.remote_start, (void *)t.local_start, length, copy_piece, &t);
    assert(result == (fail_at ? -71 : 0));
    assert(fail_at ? t.calls == fail_at && t.completed < length : t.completed == length);
    uint8_t *target = write ? remote_mem : local_mem;
    size_t offset = write ? roff : loff;
    uint8_t guard = write ? 0xA5 : 0xC3;
    for (size_t i = 0; i < offset; ++i) assert(target[i] == guard);
    assert(!memcmp(target + offset, source, t.completed));
    for (size_t i = offset + t.completed; i < CAP; ++i) assert(target[i] == guard);
}

static int count_only(uint64_t remote, void *local, size_t length, void *context) {
    int *count = context;
    assert(remote == UINT64_MAX && (uintptr_t)local == UINTPTR_MAX && length == 1);
    ++*count; return 0;
}

int main(void) {
    static const size_t lengths[] = {0, 1, 4095, 4096, 4097, 30720, 65536, (3u << 20) + 17};
    for (int write = 0; write <= 1; ++write) {
        for (size_t i = 0; i < sizeof lengths / sizeof *lengths; ++i) {
            transfer_case(lengths[i], 0, 0, write, 0);
            transfer_case(lengths[i], 4094, 4095, write, 0);
            transfer_case(lengths[i], 4095, 73, write, 0);
        }
        transfer_case(65536, 4094, 4095, write, 3);
    }
    int calls = 0;
    assert(!fb_copy_bounded(0, NULL, 0, NULL, NULL));
    assert(fb_copy_bounded(0, local_mem, 1, count_only, &calls) == -1);
    assert(fb_copy_bounded(REMOTE, NULL, 1, count_only, &calls) == -1);
    assert(fb_copy_bounded(UINT64_MAX - 3, local_mem, 5, count_only, &calls) == -1);
    assert(fb_copy_bounded(REMOTE, (void *)(UINTPTR_MAX - 3), 5, count_only, &calls) == -1);
    assert(fb_copy_bounded(REMOTE, local_mem, 1, NULL, NULL) == -1);
    assert(!calls);
    assert(!fb_copy_bounded(UINT64_MAX, (void *)UINTPTR_MAX, 1, count_only, &calls) && calls == 1);
    puts("copy bounds tests passed");
    return 0;
}
