// The game memory layers run against counting kernel stubs. Two parts.
// 1. host.c as 0.2.5 (gate_block.h, extracted by owntex_test.py): the flag-off path makes no process lookup at all, a copy is one
//    process copy, and a failed copy walks the game's page tables as before.
// 2. owntex.c's own wrappers (owntex_block.h, extracted by owntex_test.py): they reach the game only while the process owntex took
//    is still the running one. Nothing before a copy, nothing after it, and no piece after the game has gone. They never walk.
#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/types.h>
#include "copy_bounds.h"
#define KERNEL_OFFSET_VMSPACE_VM_PMAP 0x40
#define KERNEL_OFFSET_PROC_P_VMSPACE 0x30
#pragma clang diagnostic ignored "-Wunused-function"

// Two processes. A process's vmspace is at proc + 0x1000, and its page tables are at cr3 = 0x2000 (A) or 0x6000 (B) with the
// directmap at 0x100000 (physical 0x2000 is the root). Physical memory: 0x7000 and 0x8000 are the two pages of VA 0x1000, 0x2000.
#define PROC_A 0x9000
#define PROC_B 0xa000
#define DMAP 0x100000
static intptr_t live_proc;                          // what kernel_get_proc finds for the pid (0: none)
static int get_calls;                              // kernel_get_proc lookups
static int calls_proc, calls_walk, calls_phys, proc_copy_fails, exit_in_copy, phys_exit_after, proc_exit_after, proc_pieces;
static int phys_copies;
static uint64_t cr3_of(intptr_t proc) { return proc == PROC_B ? 0x6000 : 0x2000; }
static uint64_t pt_read(uint64_t phys) {   // the walk's table entries for VA 0x1000 and 0x2000
    switch (phys) {
        case 0x2000: return 0x3001; case 0x3000: return 0x4001; case 0x4000: return 0x5001;
        case 0x5008: return 0x7001; case 0x5010: return 0x8001;
    }
    return 0;
}
intptr_t kernel_get_proc(pid_t pid) { (void)pid; get_calls++; return live_proc; }
// Reads at proc + 0x30 (the vmspace of a process) or a table entry in the directmap (the walk).
uint64_t kernel_getlong(intptr_t addr) {
    if (addr == PROC_A + KERNEL_OFFSET_PROC_P_VMSPACE || addr == PROC_B + KERNEL_OFFSET_PROC_P_VMSPACE)
        return (uint64_t)(addr - KERNEL_OFFSET_PROC_P_VMSPACE + 0x1000);
    calls_walk++;
    return pt_read((uint64_t)addr - DMAP);
}
// The pmap of the process whose vmspace is addressed by the attach (vmspace + 0x40 + 32), else a physical copy.
int32_t kernel_copyout(intptr_t kaddr, void *udaddr, size_t len) {
    if (kaddr == PROC_A + 0x1000 + KERNEL_OFFSET_VMSPACE_VM_PMAP + 32 || kaddr == PROC_B + 0x1000 + KERNEL_OFFSET_VMSPACE_VM_PMAP + 32) {
        uint64_t *d = udaddr; assert(len == 16);
        d[1] = cr3_of(kaddr - 0x1000 - KERNEL_OFFSET_VMSPACE_VM_PMAP - 32); d[0] = DMAP + d[1];
        return 0;
    }
    calls_phys++; (void)udaddr; (void)len;
    if (++phys_copies == phys_exit_after) live_proc = 0;   // the game ends during this piece
    return 0;
}
int32_t kernel_copyin(const void *udaddr, intptr_t kaddr, size_t len) {
    (void)udaddr; (void)kaddr; (void)len; calls_phys++;
    if (++phys_copies == phys_exit_after) live_proc = 0;
    return 0;
}
int kernel_proc_copyin(pid_t pid, const void *buf, intptr_t addr, size_t len) {
    (void)pid; (void)buf; (void)addr; (void)len; calls_proc++;
    if (exit_in_copy) live_proc = 0;
    if (proc_exit_after && ++proc_pieces == proc_exit_after) live_proc = 0;   // the game ends after this piece
    return proc_copy_fails;
}
int kernel_proc_copyout(pid_t pid, intptr_t addr, void *buf, size_t len) {
    (void)pid; (void)addr; (void)buf; (void)len; calls_proc++;
    if (exit_in_copy) live_proc = 0;
    if (proc_exit_after && ++proc_pieces == proc_exit_after) live_proc = 0;
    return proc_copy_fails;
}

#include "gate_block.h"    // host.c, 0.2.5: g_pid .. dr_pixels
#include "owntex_block.h"  // owntex.c: ot_proc .. ot_w64

static void reset(void) { calls_proc = calls_walk = calls_phys = phys_copies = get_calls = proc_pieces = 0; }
int main(void) {
    const uint64_t game_va = 0x1000;
    uint32_t v = 0; uint8_t px[16] = {0}; static uint8_t big[0x2000] __attribute__((aligned(4096)));   // (one piece per page)
    g_pid = 42;

    // Part 1: 0.2.5 on the flag-off path. The attach is 0.2.5's own: one lookup in proc_cr3.
    live_proc = PROC_A; reset();
    g_cr3 = proc_cr3(42);
    assert(g_cr3 == 0x2000 && g_dmap == DMAP && get_calls == 1);
    reset(); assert(dr(game_va, &v, 4) == 0 && calls_proc == 1 && get_calls == 0 && calls_walk == 0);
    reset(); assert(dw(game_va, &v, 4) == 0 && calls_proc == 1 && get_calls == 0);
    reset(); assert(dr_pixels(game_va, px, sizeof px) == 0 && calls_proc == 1 && get_calls == 0);
    reset(); assert(dw_pixels(game_va, px, sizeof px) == 0 && calls_proc == 1 && get_calls == 0);
    // a failed process copy walks the game's page tables, piece by piece (0.2.5's fallback)
    proc_copy_fails = 1; reset(); assert(dr(game_va, &v, 4) == 0 && calls_phys == 1 && get_calls == 0);
    proc_copy_fails = 0;
    reset(); assert(prw(game_va, big, 0x1000, 0) == 0 && calls_phys == 1);
    puts("0.2.5 flag-off memory path: no lookup, one process copy, walk fallback as 0.2.5");

    // Part 2: owntex's wrappers. With no owntex game (ot_proc 0) nothing reaches the game, not even the lookup.
    ot_proc = 0; reset();
    assert(ot_dr(game_va, &v, 4) == -1 && ot_dw(game_va, &v, 4) == -1 && ot_dr_pixels(game_va, px, sizeof px) == -1 &&
           ot_dw_pixels(game_va, px, sizeof px) == -1);
    assert(calls_proc == 0 && get_calls == 0 && calls_walk == 0 && calls_phys == 0);
    // The game owntex took is the running process: the lookup before and after each copy (2 lookups, 1 copy).
    ot_proc = PROC_A; live_proc = PROC_A; reset();
    assert(ot_dr(game_va, &v, 4) == 0 && calls_proc == 1 && get_calls == 2);
    reset(); assert(ot_dw(game_va, &v, 4) == 0 && calls_proc == 1 && get_calls == 2);
    reset(); assert(ot_dw_pixels(game_va, px, sizeof px) == 0 && calls_proc == 1);
    reset(); assert(ot_dr_pixels(game_va, px, sizeof px) == 0 && calls_proc == 1);
    // owntex never walks: a failed process copy is a failure, with no walk and no physical copy
    proc_copy_fails = 1; reset();
    assert(ot_dr(game_va, &v, 4) == -1 && calls_walk == 0 && calls_phys == 0);
    assert(ot_dr_pixels(game_va, px, sizeof px) == -1 && calls_walk == 0 && calls_phys == 0);
    assert(ot_dw(game_va, &v, 4) == -1 && calls_walk == 0 && calls_phys == 0);
    proc_copy_fails = 0;
    // The game exited: nothing reaches its memory, and the lookup alone is made.
    live_proc = 0; reset();
    assert(ot_dr(game_va, &v, 4) == -1 && calls_proc == 0 && get_calls == 1);
    assert(ot_dw_pixels(game_va, px, sizeof px) == -1 && calls_proc == 0);
    // Another process under the same pid is not this game: the copy that would succeed is not made.
    live_proc = PROC_B; reset();
    assert(ot_dr(game_va, &v, 4) == -1 && ot_dw(game_va, &v, 4) == -1 && calls_proc == 0);
    assert(ot_dr_pixels(game_va, px, sizeof px) == -1 && ot_dw_pixels(game_va, px, sizeof px) == -1 && calls_proc == 0);
    // The game ends during a successful copy: the copy is not a success (the lookup after it).
    live_proc = PROC_A; exit_in_copy = 1; reset();
    assert(ot_dr(game_va, &v, 4) == -1 && calls_proc == 1);
    live_proc = PROC_A; exit_in_copy = 1; reset(); assert(ot_dw(game_va, &v, 4) == -1 && calls_proc == 1);
    live_proc = PROC_A; exit_in_copy = 1; reset(); assert(ot_dw_pixels(game_va, px, sizeof px) == -1 && calls_proc == 1);
    live_proc = PROC_A; exit_in_copy = 1; reset(); assert(ot_dr_pixels(game_va, px, sizeof px) == -1 && calls_proc == 1);
    exit_in_copy = 0;
    // A transfer of two pages loses the game after its first piece: no second piece. Without the loss, both pieces.
    live_proc = PROC_A; proc_exit_after = 1; reset();
    assert(ot_dr(game_va, big, sizeof big) == -1 && calls_proc == 1);
    live_proc = PROC_A; proc_exit_after = 0; reset();
    assert(ot_dr(game_va, big, sizeof big) == 0 && calls_proc == 2);
    puts("owntex game memory gate passed");
    return 0;
}
