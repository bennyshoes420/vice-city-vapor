"""The game access calls (fbgame.h, client.c's phone_game_*), kwrap.c's lock and App(game=...), on the PC.

Run from the repo root: python3 tests/game_api_test.py
"""

import argparse
import os
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
RT = ROOT / "sdk/runtime"

HARNESS = r'''
#include <assert.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <unistd.h>
#define FB_GAME_PARAMS {DIR "/missing.json", DIR "/other.json", DIR "/param.json"}
#include "fbgame.h"

// a fake game: 4 KB at 0x10000
static uint8_t mem[4096];
static _Atomic int inside, worst;
static void enter(void) { int n = ++inside; if (n > worst) worst = n; usleep(50); --inside; }
int __real_kernel_proc_copyout(pid_t p, intptr_t a, void *b, size_t n) {
    enter(); if (p != 77 || a < 0x10000 || a + n > 0x10000 + sizeof mem) return -1; memcpy(b, mem + (a - 0x10000), n); return 0; }
int __real_kernel_proc_copyin(pid_t p, const void *b, intptr_t a, size_t n) {
    enter(); if (p != 77 || a < 0x10000 || a + n > 0x10000 + sizeof mem) return -1; memcpy(mem + (a - 0x10000), b, n); return 0; }
int __real_kernel_copyin(const void *u, intptr_t k, size_t n) { enter(); return 0; }
int __real_kernel_copyout(intptr_t k, void *u, size_t n) { enter(); return 0; }
uint64_t __real_kernel_getlong(intptr_t a) { enter(); return 0; }
intptr_t __real_kernel_get_proc(pid_t p) { enter(); return 0; }
int __real_kernel_get_vmem_protection(pid_t p, intptr_t a, size_t n) { return 0; }
int __real_kernel_set_vmem_protection(pid_t p, intptr_t a, size_t n, int prot) { return 0; }
int __wrap_kernel_proc_copyout(pid_t p, intptr_t a, void *b, size_t n);
int __wrap_kernel_proc_copyin(pid_t p, const void *b, intptr_t a, size_t n);
int kernel_proc_copyout(pid_t p, intptr_t a, void *b, size_t n) { return __wrap_kernel_proc_copyout(p, a, b, n); }
int kernel_proc_copyin(pid_t p, const void *b, intptr_t a, size_t n) { return __wrap_kernel_proc_copyin(p, b, a, n); }

// client.c's game part, with what it uses
static int g_game;
static int req_i = -2, req_met = -2;
static void L(const char *f, ...) { (void)f; }
static void phone_require(int i, int met) { req_i = i; req_met = met; }
#define APP_GAME "01.002.001"
#define APP_REQ_GAME 3
#define PHONE_GAME_OK FB_GAME_OK
#define PHONE_GAME_GONE FB_GAME_GONE
#define PHONE_GAME_WRONG FB_GAME_WRONG
CLIENT

static void put(const char *name, const char *text) {
    char p[512]; snprintf(p, sizeof p, "%s/%s", DIR, name); FILE *f = fopen(p, "w"); fputs(text, f); fclose(f); }
static void *hammer(void *x) {
    uint8_t b[8];
    for (int i = 0; i < 200; i++) { assert(!phone_game_read(0x10000 + 8 * (i % 16), b, 8)); assert(!phone_game_write(0x10100, b, 8)); }
    return x;
}
int main(void) {
    char v[24];
    // version: the first readable file of the right title
    put("other.json", "{\"titleId\": \"PPSA00000\", \"contentVersion\": \"09.000.000\"}");
    put("param.json", "{\n \"contentVersion\" : \"01.002.001\",\n \"titleId\": \"PPSA38500\"}");
    assert(!fb_game_version(v, sizeof v) && !strcmp(v, "01.002.001"));
    // no game: nothing read, writes say so
    double t = 100; game_tick(t);
    assert(!strcmp(phone_game_version(), "") && phone_game_supported() == -1);
    uint32_t x = 5; assert(phone_game_read(0x10000, &x, 4) == PHONE_GAME_GONE && phone_game_write(0x10000, &x, 4) == PHONE_GAME_GONE);
    // the right build
    g_game = 77; game_tick(t += 0.1);
    assert(!strcmp(phone_game_version(), "01.002.001") && phone_game_supported() == 1 && req_i == 3 && req_met == 1);
    x = 0x1234; assert(!phone_game_write(0x10010, &x, 4)); x = 0; assert(!phone_game_read(0x10010, &x, 4) && x == 0x1234);
    assert(phone_game_read(0x20000, &x, 4) == FB_GAME_FAULT && phone_game_read(0x10000, NULL, 4) == FB_GAME_BAD);
    // a game process change: not supported until game_tick has read the new one
    g_game = 78; assert(phone_game_supported() == -1 && phone_game_write(0x10010, &x, 4) == PHONE_GAME_WRONG);
    g_game = 77; game_tick(t += 0.1);
    // another build: the Needs screen, writes refused, reads still work
    put("param.json", "{\"titleId\": \"PPSA38500\", \"contentVersion\": \"01.003.000\"}");
    g_game = 79; game_tick(t += 0.1);
    assert(phone_game_supported() == 0 && req_met == 0);
    // (pid 79 isn't the fake game's 77: the read fails in the "kernel", not before)
    assert(phone_game_write(0x10010, &x, 4) == PHONE_GAME_WRONG && phone_game_read(0x10010, &x, 4) == FB_GAME_FAULT);
    // unreadable version: not known (the app as usual, writes refused), asked again after 5 s
    unlink(DIR "/param.json"); unlink(DIR "/other.json");
    g_game = 77; game_tick(t += 0.1);
    assert(phone_game_supported() == -1 && req_met == 1 && phone_game_write(0x10010, &x, 4) == PHONE_GAME_WRONG);
    put("param.json", "{\"titleId\": \"PPSA38500\", \"contentVersion\": \"01.002.001\"}");
    game_tick(t += 1); assert(phone_game_supported() == -1);
    game_tick(t += 5); assert(phone_game_supported() == 1);
    // the lock: 4 threads at once never overlap inside the kernel calls once enabled
    kwrap_enable();
    pthread_t th[4]; for (int i = 0; i < 4; i++) pthread_create(&th[i], NULL, hammer, NULL);
    for (int i = 0; i < 4; i++) pthread_join(th[i], NULL);
    assert(worst == 1);
    puts("game api ok");
    return 0;
}
'''

LAYOUT = r'''
import sys
sys.path.insert(0, SDK)
from phonekit import App
from phonekit.ui import *
app = App(name='Game Test', slug='gametest', glyph='APP_ICON_AI_ASSISTANT_SMALL', game='01.002.001',
          requires=[('Other', 'example.com')])
@app.screen
def screen():
    return stack('STACK_T', [label('TXT_T', 'hi')])
app.main()
'''


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cc", default="clang")
    args = parser.parse_args()
    src = (RT / "client.c").read_text(encoding="utf-8")
    client = src[src.index("// ---- the game's memory and build"):src.index("int phone_trigger(const char *name) {")]
    with tempfile.TemporaryDirectory() as d:
        c = Path(d) / "t.c"
        c.write_text(HARNESS.replace("CLIENT", client).replace("DIR", '"%s"' % d), encoding="utf-8")
        exe = Path(d) / "t"
        subprocess.run([args.cc, "-std=gnu11", "-Wall", "-Werror", "-Wno-unused-function", "-I%s" % RT, str(c), str(RT / "kwrap.c"),
                        "-o", str(exe), "-pthread"], check=True)
        subprocess.run([str(exe)], check=True)

        # App(game=...): a requirement after the app's own, its index and the build in app_gen.h and app.json
        lay = Path(d) / "app"; lay.mkdir()
        (lay / "layout.py").write_text(LAYOUT.replace("SDK", repr(str(ROOT / "sdk/layout"))), encoding="utf-8")
        subprocess.run([sys.executable, "layout.py", "build"], cwd=lay, check=True, stdout=subprocess.DEVNULL)
        gen = (lay / "build/app_gen.h").read_text()
        assert '#define APP_GAME "01.002.001"' in gen and "#define APP_REQ_GAME 1 " in gen, gen
        assert '{"GTA VI 1.2.1", "This app only works with that game version"}' in gen, gen
        assert '"game": "01.002.001"' in (lay / "build/app.json").read_text()
    print("App(game=) ok")


if __name__ == "__main__":
    main()
