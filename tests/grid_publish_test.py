"""Compile the isolated production C grid publisher against guarded host mocks.

Usage: python tests/grid_publish_test.py --cc clang
No PS5 calls, game addresses, or generated payloads are used.
"""
import argparse
import os
from pathlib import Path
import subprocess

p = argparse.ArgumentParser()
p.add_argument('--cc', default='clang')
args = p.parse_args()
root = Path(__file__).resolve().parents[1]
source = (root / 'sdk/runtime/host.c').read_text(encoding='utf-8')
start = source.index('static int grid_publish(')
end = source.index('static void grid_tick(', start)
function = source[start:end]
harness = r'''
#include <assert.h>
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
enum { GN = 1, GCNT, GREQ, GTAB };
static uint32_t previous, appended;
static int g_gdirty, g_gpend, reads, writes, fail_read, fail_write;
static int dr(uint64_t address, void *out, size_t n) {
    assert(n == 4 && (address == GN || address == GCNT));
    if (++reads == fail_read) return -1;
    *(uint32_t *)out = address == GN ? previous : appended; return 0;
}
static int w32(uint64_t address, uint32_t value) {
    assert(address == GN || address == GREQ);
    if (++writes == fail_write) return -1;
    if (address == GN) previous = value;
    return 0;
}
static int dw(uint64_t address, const void *data, size_t n) {
    assert(address == GTAB && data && n == 16);
    return ++writes == fail_write ? -1 : 0;
}
'''
harness += function
harness += r'''
static void reset(uint32_t count, uint32_t appends) {
    previous = count; appended = appends; g_gdirty = 1; g_gpend = 0;
    reads = writes = fail_read = fail_write = 0;
}
int main(void) {
    const uint64_t table[2] = {100, 200};
    reset(0, 0); assert(grid_publish(table, 0) == 0 && !writes && !g_gdirty && !g_gpend);
    reset(1, 0); assert(grid_publish(table, 0) == 1 && writes == 3 && !previous && g_gpend);
    reset(0, 1); assert(grid_publish(table, 0) == 1 && writes == 3 && g_gpend); // adopted list removal
    reset(0, 0); assert(grid_publish(table, 1) == 1 && writes == 4 && previous == 1 && g_gpend);
    for (int i = 1; i <= 4; ++i) {
        reset(0, 0); fail_write = i;
        assert(grid_publish(table, 1) == -1 && writes == i && g_gdirty && !g_gpend);
    }
    for (int i = 1; i <= 2; ++i) {
        reset(1, 0); fail_read = i;
        assert(grid_publish(table, 0) == -1 && !writes && g_gdirty && !g_gpend);
    }
    reset(0, 0); assert(grid_publish(table, 0) == 0 && !writes); // next game's fresh control block
    puts("grid publication guards passed"); return 0;
}
'''
out = root / 'tests/build'
out.mkdir(parents=True, exist_ok=True)
c = out / 'grid_publish_host.c'
c.write_text(harness, encoding='utf-8')
exe = out / ('grid_publish_host.exe' if os.name == 'nt' else 'grid_publish_host')
subprocess.run([args.cc, '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror',
                str(c), *(['-static'] if os.name == 'nt' else []), '-o', str(exe)], check=True)
subprocess.run([str(exe)], check=True)
