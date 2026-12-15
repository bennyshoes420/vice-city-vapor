#!/usr/bin/env python3
"""The shared game address table: sdk/game/*.txt are well formed (tools/gametable.py check), phoned's check of a table
against the running game (host.c sym_tick, on a made-up game's memory) and the readers (fbgame.h fb_sym, fb_syms_ready).
Run from the repo root: python3 tests/gametable_test.py"""
import glob
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'sdk/tools'))
import gametable  # noqa: E402

# the SDK's own tables
assert gametable.check(glob.glob(str(ROOT / 'sdk/game/*.txt'))) == 0
assert gametable.parse(str(ROOT / 'sdk/game/01.002.001.txt'))

HARNESS = r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <sys/types.h>
#include "proto.h"
#include "fbgame.h"
static int fb_put(const char *path, const void *b, size_t n) { FILE *f = fopen(path, "wb"); if (!f) return -1; fwrite(b, 1, n, f); fclose(f); return 0; }
#include "gamesyms.h"
#define L(...) (printf(__VA_ARGS__), putchar('\n'))
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); return 1; } } while (0)
static pid_t g_pid = -1; static uint64_t g_cr3;
static uint8_t code[0x100], data_site[0x10]; static int readable = 1;
static int prw(uint64_t va, void *b, size_t n, int w) {   /* the game's code: 0x1000.. and an instruction at 0x2000 */
    if (w || !readable) return -1;
    if (va >= 0x1000 && va + n <= 0x1100) { memcpy(b, code + (va - 0x1000), n); return 0; }
    if (va == 0x2000 && n == 16) { memcpy(b, data_site, 16); return 0; }
    return -1;
}
/* phoned's hook ledger (host.c hk_*): a mod's jump at a table entry, with the game's bytes it replaced */
static struct { char tag[32]; uint64_t at; uint32_t n; uint8_t orig[16]; } g_hk[4]; static int g_hkn;
static void hk_load(void) {}
#define TX_LO 0x1000ull   /* the made-up game's own code */
#define TX_HI 0x1100ull
/*@HOST@*/
static void put(const char *name, const char *text) {
    char p[512]; snprintf(p, sizeof p, "%s/%s", DIR, name); FILE *f = fopen(p, "w"); fputs(text, f); fclose(f); }
int main(void) {
    for (int i = 0; i < 0x100; i++) code[i] = (uint8_t)i;
    memcpy(data_site, GSYM_0[1].b, 16);
    double t = 100;
    /* no game: the file says so, and nobody gets an address */
    sym_tick(t); CHECK(!fb_syms_ready(5) && !fb_sym(5, "CODE_A") && !fb_sym(0, "CODE_A"));
    /* a game of the table's version: the entries that match */
    put("param.json", "{\"titleId\": \"PPSA38500\", \"contentVersion\": \"01.002.001\"}");
    g_pid = 5; g_cr3 = 1; sym_tick(t += 1);
    CHECK(fb_syms_ready(5) && !fb_syms_ready(6));
    CHECK(fb_sym(5, "CODE_A") == 0x1010 && fb_sym(5, "DATA_B") == 0xe0ec6c0 && !fb_sym(5, "CODE_C") && !fb_sym(5, "CODE"));
    CHECK(fb_sym(0, "CODE_A") == 0x1010 && !fb_sym(6, "CODE_A"));   /* another game process: not yet */
    sym_tick(t += 5); CHECK(fb_sym(5, "CODE_A") == 0x1010);          /* once per game process */
    /* a new game process, its code not readable at first: asked again, then checked */
    readable = 0; g_pid = 6; sym_tick(t += 1); CHECK(!fb_syms_ready(6));
    readable = 1; sym_tick(t += 0.5); CHECK(!fb_syms_ready(6));    /* (once a second) */
    sym_tick(t += 1); CHECK(fb_syms_ready(6) && fb_sym(6, "CODE_A") == 0x1010);
    /* another game build: the bytes don't match, nothing handed out */
    code[0x10] ^= 0xff; memset(data_site, 0, 16); g_pid = 7; sym_tick(t += 1);
    CHECK(fb_syms_ready(7) && !fb_sym(7, "CODE_A") && !fb_sym(7, "DATA_B"));
    /* a version without a table: none; the version not readable: the table that matches best */
    code[0x10] ^= 0xff; memcpy(data_site, GSYM_0[1].b, 16);
    put("param.json", "{\"titleId\": \"PPSA38500\", \"contentVersion\": \"01.003.000\"}");
    g_pid = 8; sym_tick(t += 1); CHECK(fb_syms_ready(8) && !fb_sym(8, "CODE_A"));
    remove(DIR "/param.json"); g_pid = 9; sym_tick(t += 1); CHECK(fb_sym(9, "CODE_A") == 0x1010);
    /* a mod's jump written through phoned's hook sites at CODE_A: still a match (the ledger has the game's bytes) */
    code[0x12] = 0xe9; code[0x13] = 0xaa; g_hkn = 1; g_hk[0].at = 0x1012; g_hk[0].n = 2; g_hk[0].orig[0] = 0x12; g_hk[0].orig[1] = 0x13;
    g_pid = 10; sym_tick(t += 1); CHECK(fb_sym(10, "CODE_A") == 0x1010);
    g_hkn = 0; g_pid = 11; sym_tick(t += 1); CHECK(fb_syms_ready(11) && !fb_sym(11, "CODE_A"));   /* without it: not this build */
    code[0x12] = 0x12; code[0x13] = 0x13;
    /* another mod's jump at CODE_A, written by itself (out of the game's code, nops after it), and a mod chained to it
       through the hook sites (the ledger's bytes are that jump): checked past it */
    { int32_t rel = 0x7000 - (0x1010 + 5); code[0x10] = 0xe9; memcpy(code + 0x11, &rel, 4); code[0x15] = code[0x16] = 0x90; }
    g_pid = 12; sym_tick(t += 1); CHECK(fb_sym(12, "CODE_A") == 0x1010);
    uint8_t own[8]; memcpy(own, code + 0x10, 8); memcpy(g_hk[0].orig, own, 8); g_hkn = 1; g_hk[0].at = 0x1010; g_hk[0].n = 8;
    { int32_t rel = 0x9000 - (0x1010 + 5); memcpy(code + 0x11, &rel, 4); }
    g_pid = 13; sym_tick(t += 1); CHECK(fb_sym(13, "CODE_A") == 0x1010);
    g_hkn = 0; memcpy(code + 0x10, own, 8);
    code[0x1e] ^= 0xff; g_pid = 14; sym_tick(t += 1); CHECK(fb_syms_ready(14) && !fb_sym(14, "CODE_A"));   /* the rest differs: not this build */
    code[0x1e] ^= 0xff;
    { int32_t rel = 0x1080 - (0x1010 + 5); memcpy(code + 0x11, &rel, 4); }   /* a jump into the game's own code: compared as it is */
    g_pid = 15; sym_tick(t += 1); CHECK(fb_syms_ready(15) && !fb_sym(15, "CODE_A"));
    for (int i = 0x10; i < 0x18; i++) code[i] = (uint8_t)i;
    g_pid = -1; sym_tick(t += 1); CHECK(!fb_syms_ready(9) && !fb_sym(9, "CODE_A"));   /* the game closed */
    puts("game table ok");
    return 0;
}
'''


def expect_bad(text, d):
    p = os.path.join(d, '01.002.001.txt')
    open(p, 'w').write(text)
    try:
        gametable.check([p])
    except ValueError:
        return
    raise AssertionError('accepted: ' + text)


def main():
    s = (ROOT / 'sdk/runtime/host.c').read_text()
    host = s[s.index('// ---- game addresses for apps (sdk/game/'):s.index('static void nc_tick(double t) {')]
    with tempfile.TemporaryDirectory() as d:
        # check: bad lines, names twice, a file not named after a version, an @site that doesn't refer to its address
        expect_bad('lower_case 0x1000 ' + '00' * 16 + '\n', d)
        expect_bad('A 0x1000 ' + '00' * 15 + '\n', d)
        expect_bad('A 0x1000 ' + '00' * 16 + '\nA 0x1000 ' + '00' * 16 + '\n', d)
        expect_bad('A 0x1000 @0x2000 ' + '00' * 16 + '\n', d)
        try:
            gametable.check([os.path.join(d, 'table.txt')]); raise AssertionError('accepted table.txt')
        except ValueError:
            pass
        # a table: code at 0x1010 (its bytes), data at 0xe0ec6c0 through a mov at 0x2000, code at 0x1020 (wrong bytes)
        site = 0x2000
        mov = bytes([0x48, 0x8b, 0x05]) + struct.pack('<i', 0xe0ec6c0 - (site + 7)) + bytes(9)
        assert gametable.refers(site, mov, 0xe0ec6c0)
        game = Path(d) / 'game'; game.mkdir()
        (game / '01.002.001.txt').write_text('# a test\nCODE_A 0x1010 %s\nDATA_B 0xe0ec6c0 @%#x %s   # (a comment)\nCODE_C 0x1020 %s\n' % (
            bytes(range(0x10, 0x20)).hex(), site, mov.hex(), bytes(16).hex()))
        assert gametable.check([str(game / '01.002.001.txt')]) == 0
        assert gametable.header(os.path.join(d, 'gamesyms.h'), [str(game / '01.002.001.txt')]) == 0
        c = Path(d) / 't.c'
        c.write_text(HARNESS.replace('/*@HOST@*/', host).replace('DIR', '"%s"' % d))
        exe = Path(d) / 't'
        subprocess.run(['cc', '-std=gnu11', '-Wall', '-Werror', '-Wno-unused-function', '-Wno-misleading-indentation', '-DFB_ROOT="%s"' % d,
                        '-DFB_GAME_PARAMS={"%s/param.json"}' % d, '-I%s' % (ROOT / 'sdk/runtime'), '-I%s' % d, str(c), '-o', str(exe)], check=True)
        os.makedirs(os.path.join(d, 'phoned'), exist_ok=True)
        subprocess.run([str(exe)], check=True)
    print('game table ok')


if __name__ == '__main__':
    main()
