#!/usr/bin/env python3
"""phone_text_input (FruitBasket 0.2.9, sdk/runtime/text_input.h): the thunk's bytes are the instructions its comment
lists (assembled with nasm), and the UTF-8 <-> UTF-16 conversions keep whole characters within their limits.
Run from the repo root: python3 tests/text_input_test.py (clang, nasm)"""
import os, re, subprocess, sys
out = 'tests/build'; os.makedirs(out, exist_ok=True)
src = open('sdk/runtime/text_input.h').read()

# ---- the thunk ----
listing = re.search(r'//   (push rbx.*?)\n//   (mov rcx.*?)\n', src)
asm = 'bits 64\n' + '\n'.join(i.strip() for l in listing.groups() for i in l.split(' / ')) + '\n'
open(out + '/ti_thunk.asm', 'w').write(asm)
subprocess.run(['nasm', '-f', 'bin', '-o', out + '/ti_thunk.bin', out + '/ti_thunk.asm'], check=True)
want = open(out + '/ti_thunk.bin', 'rb').read()
got = bytes(int(x, 16) for x in re.findall(r'0x([0-9a-f]{2})', re.search(r'TI_THUNK\[\] = \{(.*?)\};', src, re.S).group(1)))
assert got == want, ('thunk bytes', got.hex(), want.hex())

# ---- the conversions ----
fns = src[src.index('static size_t ti_to16('):src.index('static int ti_call(')]
c = '#include <stdint.h>\n#include <stdio.h>\n#include <string.h>\n' + fns + r'''
#define CHECK(x) do { if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); return 1; } } while (0)
int main(void) {
    uint16_t u[8]; char o[16];
    CHECK(ti_to16(u, 8, "Hi") == 2 && u[0] == 'H' && u[1] == 'i');
    CHECK(ti_to16(u, 8, "\xc3\xa9\xe2\x82\xac") == 2 && u[0] == 0xe9 && u[1] == 0x20ac);
    CHECK(ti_to16(u, 8, "\xf0\x9f\x8d\x8e") == 2 && u[0] == 0xd83c && u[1] == 0xdf4e);   // a pair
    CHECK(ti_to16(u, 1, "\xf0\x9f\x8d\x8e") == 0);                                       // a pair doesn't fit in 1
    CHECK(ti_to16(u, 2, "abc") == 2 && ti_to16(u, 8, NULL) == 0);
    uint16_t s[] = {'O', 0xe9, 0x20ac, 0xd83c, 0xdf4e, 0};
    ti_to8(o, sizeof o, s, 6); CHECK(!strcmp(o, "O\xc3\xa9\xe2\x82\xac\xf0\x9f\x8d\x8e"));
    ti_to8(o, 6, s, 6); CHECK(!strcmp(o, "O\xc3\xa9"));        // the euro sign doesn't fit: cut before it
    ti_to8(o, sizeof o, s, 2); CHECK(!strcmp(o, "O\xc3\xa9")); // n units at most
    uint16_t lone[] = {0xd83c, 'a', 0}; ti_to8(o, sizeof o, lone, 3); CHECK(strlen(o) == 4 && o[3] == 'a');
    printf("text input: ok\n"); return 0;
}
'''
open(out + '/text_input_test.c', 'w').write(c)
subprocess.run(['clang', '-O1', '-Wall', '-Werror', '-o', out + '/text_input_test', out + '/text_input_test.c'], check=True)
if subprocess.call([out + '/text_input_test']): sys.exit('FAIL: text input')
