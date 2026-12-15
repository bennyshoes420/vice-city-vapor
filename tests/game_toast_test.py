#!/usr/bin/env python3
"""Game toasts (phone_toast / phone_help_text, FruitBasket 0.2.9): the cave (fs.asm) run on this PC against stand-ins for
the game functions it calls, mapped at their real addresses (game_toast_cave_test.c); phoned's section (host.c "game
toasts") against a fake game (game_toast_host_test.c); and checks that tie them together: the game code phoned checks
refers to exactly what the cave calls, the address table has the same addresses, the control-block offsets agree.
Run from the repo root: python3 tests/game_toast_test.py (x86-64 Linux, clang, nasm)"""
import os, re, struct, subprocess, sys
sys.path.insert(0, 'sdk/tools')
import gametable
out = 'tests/build'; os.makedirs(out, exist_ok=True)
rt = 'sdk/runtime'
host = open(rt + '/host.c').read()
fs = open(rt + '/fs.asm').read()
pp = open(rt + '/pp.asm').read()
spring = open(rt + '/spring.inc').read()

# ---- the cave, run ----
subprocess.run([sys.executable, rt + '/mkcaves.py', out], check=True, stdout=subprocess.DEVNULL)
subprocess.run(['clang', '-O1', '-Wall', '-Werror', '-mno-red-zone', '-o', out + '/game_toast_cave_test', 'tests/game_toast_cave_test.c'], check=True)
if subprocess.call([out + '/game_toast_cave_test', out + '/nt.bin', out + '/fs.bin']): sys.exit('FAIL: the cave test')

# ---- phoned's section, against a fake game ----
sec = host[host.index('// ---- game toasts (PH_TOAST)'):host.index('static void fpage_tick(double t) {')]
pdir = os.path.abspath(out + '/toast_pdir'); os.makedirs(pdir, exist_ok=True)
open(out + '/game_toast_host_test.c', 'w').write(open('tests/game_toast_host_test.c').read().replace('/*@HOST@*/', sec))
subprocess.run(['clang', '-O1', '-Wall', '-Werror', '-Wno-unused-function', '-Isdk/runtime', '-DPDIR="%s"' % pdir,
                '-o', out + '/game_toast_host_test', out + '/game_toast_host_test.c'], check=True)
if subprocess.call([out + '/game_toast_host_test']): sys.exit('FAIL: the phoned test')

# ---- what phoned checks is what the cave uses ----
syms = {n: int(a, 16) for n, a in re.findall(r'\{ "(\w+)", (0x[0-9a-f]+|FEED_MGRP) \}', sec.replace('FEED_MGRP }', '0xc71f9c0 }'))}
assert len(syms) == 9, syms
table = {n: a for n, a, site, b in gametable.parse('sdk/game/01.002.001.txt')}
for n, a in syms.items(): assert table.get(n) == a, ('address table', n, hex(a), table.get(n))
code = '\n'.join(l.split(';')[0] for l in fs[fs.index('ORG FS_BODY'):].splitlines())   # (instructions, no comments)
used = {int(x, 16) for x in re.findall(r'\b(0x[0-9a-f]{6,})\b', code)}
used |= {int(re.search(r'FMGRP equ (0x[0-9a-f]+)', fs).group(1), 16)}
used -= {0x33104e7c, 0x0fffffff, 0x40400000}   # (not addresses)
assert used == set(syms.values()), ('fs.asm uses', sorted(map(hex, used - set(syms.values()))), 'phoned checks', sorted(map(hex, set(syms.values()) - used)))
# each game window refers (call rel32 / rip-relative lea or mov) to the addresses the cave relies on
sites = [(int(a, 16), bytes(int(x, 16) for x in re.findall(r'\\x([0-9a-f]{2})', b))) for a, b in re.findall(r'\{ (0x[0-9a-f]+), "((?:\\x[0-9a-f]{2}){16})" \}', sec)]
assert len(sites) == 8, sites
def targets(at, b):
    t = set()
    for i in range(len(b) - 3):
        d = struct.unpack_from('<i', b, i)[0]
        if i and b[i - 1] == 0xe8: t.add(at + i + 4 + d)   # call rel32
        t.add(at + i + 4 + d)                              # rip-relative disp32 (no immediate after it)
    return t
want = {0x25cc76e: ['FEED_MGR'], 0x25cc77b: ['GAME_NEW'], 0x25cc7a1: ['FEED_POST'], 0x25cc8a0: ['FEED_BASE_CTOR', 'FEED_TOAST_VTABLE'],
        0x25cc8bb: ['FEED_TOAST_VTABLE2'], 0x25cca58: ['GAME_STR_ASSIGN'], 0x25cb1bf: ['FEED_BASE_CTOR', 'FEED_HELP_VTABLE'], 0x25cb1cb: ['FEED_HELP_VTABLE2']}
for at, b in sites:
    assert len(b) == 16, hex(at)
    for n in want[at]: assert syms[n] in targets(at, b), ('game window', hex(at), 'does not refer to', n)
assert {n for v in want.values() for n in v} == set(syms), 'every address the cave uses is checked in the game code'

# ---- the control block: the same offsets everywhere, past the rows, in the free mapping ----
def asm_off(src, n): return int(re.search(r'^%s\s+equ CTL\+(0x[0-9a-f]+)' % n, src, re.M).group(1), 16)
for n in ('FREQ', 'FKIND', 'FRES', 'FDONE', 'FBAD', 'FMGR', 'FDUR', 'FCAT', 'FPIC', 'FTXD', 'FTXN', 'FTXT'):
    h = int(re.search(r'#define %s\s+\(CTL \+ (0x[0-9a-f]+)\)' % n, sec).group(1), 16)
    assert h == asm_off(fs, n), (n, hex(h), hex(asm_off(fs, n)))
assert asm_off(pp, 'FREQ') == asm_off(fs, 'FREQ')
assert 0x1800 <= asm_off(fs, 'FREQ') and asm_off(fs, 'FTXT') + 0x200 <= 0x1800 + int(re.search(r'#define FBLK_N (0x[0-9a-f]+)', sec).group(1), 16) <= 0x2000
assert int(re.search(r'#define RBLK_N (0x[0-9a-f]+)', host).group(1), 16) + 0x1100 <= 0x1800, 'the feed block is past the rows'
# ---- the always-on hook calls the cave only on a request, at the address phoned writes it to ----
assert re.search(r'cmp dword \[FREQ\], 1\s.*\n\s+jne (\.\w+)\n\s+push r11\n\s+call FS_BODY\n\s+pop r11\n\1:', pp), 'pp.asm: call FS_BODY while FREQ = 1'
assert int(re.search(r'FS_BODY equ (0x[0-9a-f]+)', spring).group(1), 16) == int(re.search(r'#define FCAVE (0x[0-9a-f]+)ull', host).group(1), 16)
assert 'PH_CAP_TOAST' in host[host.index('static void reply('):host.index('// ---- pictures:')], 'the ack carries PH_CAP_TOAST'
# ---- posting is on unless phoned/no_toasts exists ----
assert re.search(r'static int ft_switch\(void\) \{ return access\(NOTOASTS, F_OK\) != 0; \}', sec)
assert 'toasttest' in re.search(r'^NOT_SERVED := (.*)$', open('Makefile').read(), re.M).group(1).split('#')[0].split()
print('game toasts: ok')
