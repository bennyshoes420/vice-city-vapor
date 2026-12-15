#!/usr/bin/env python3
"""phoned's first-run cleanup (host.c cleanup_once) on a fake /data/fruitbasket: test leftovers go, the folders of apps
that are gone go when they hold only logs and run files, every installed app and any app data stay; once per version.
Run from the repo root: python3 tests/cleanup_test.py (clang)"""
import os, shutil, subprocess, sys, time
out = os.path.abspath('tests/build'); os.makedirs(out, exist_ok=True)
host = open('sdk/runtime/host.c').read()
fbu = open('sdk/runtime/fbutil.h').read()
helpers = fbu[fbu.index('static char *fb_slurp('):fbu.index('// the console\'s boot time')] + fbu[fbu.index('static int fb_put('):fbu.index('// A payload already running')]
sec = host[host.index('// First run of a new version:'):host.index('int main(void) {')]
root = out + '/cleanup_root'; shutil.rmtree(root, ignore_errors=True)
P, A = root + '/phoned', root + '/apps'
c = '''#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/stat.h>
#define FB_VERSION "9.9.9"
#define PDIR "%s"
#define FB_APPS "%s"
static int g_logsync = 1;
#define L(...) (printf(__VA_ARGS__), printf("\\n"))
%s
%s
int main(void) { cleanup_once(); return g_logsync; }
''' % (P, A, helpers, sec)
open(out + '/cleanup_test.c', 'w').write(c)
subprocess.run(['clang', '-O1', '-Wall', '-Werror', '-Wno-unused-function', '-Isdk/runtime', '-o', out + '/cleanup_test', out + '/cleanup_test.c'], check=True)
def touch(p, age=0):
    os.makedirs(os.path.dirname(p), exist_ok=True); open(p, 'w').close()
    if age: t = time.time() - age; os.utime(p, (t, t))
for n in ('logsync', 'flipms', 'codetest.log', 'phoned.log', 'syms', 'ctl', 'no_pages'): touch(P + '/' + n)
for n in ('app.elf', 'app.json', 'digamma.log', 'saves'): touch(A + '/digamma/' + n)       # installed: untouched
touch(A + '/digamma/.app.elf.tmp', 3600)                                                  # an old install's temp file: goes
touch(A + '/pedswap/app.elf'); touch(A + '/pedswap/.icon.bc7.tmp')                       # a fresh temp file: stays
for n in ('listdemo.log', 'listdemo.log.1', 'owner', 'stop'): touch(A + '/listdemo/' + n) # gone app, only run files: goes
for n in ('hello.log', 'settings.txt'): touch(A + '/hello/' + n)                         # gone app with data: stays
def run(): r = subprocess.run([out + '/cleanup_test'], capture_output=True, text=True); return r.returncode, r.stdout
rc, log = run()
assert rc == 0 and 'cleanup (first run of 9.9.9): 8 old files' in log and '1 folders' in log, log   # (3 in phoned, an old temp file, listdemo's 4)
for n in ('logsync', 'flipms', 'codetest.log'): assert not os.path.exists(P + '/' + n), n
for n in ('phoned.log', 'syms', 'ctl', 'no_pages'): assert os.path.exists(P + '/' + n), n
assert sorted(os.listdir(A + '/digamma')) == ['app.elf', 'app.json', 'digamma.log', 'saves']
assert os.path.exists(A + '/pedswap/.icon.bc7.tmp') and not os.path.exists(A + '/listdemo')
assert sorted(os.listdir(A + '/hello')) == ['hello.log', 'settings.txt']
assert open(P + '/cleaned').read() == '9.9.9\n'
touch(P + '/logsync'); rc, log = run()
assert log == '' and os.path.exists(P + '/logsync'), 'once per version'
print('cleanup: ok')
