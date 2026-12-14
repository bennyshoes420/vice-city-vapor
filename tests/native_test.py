#!/usr/bin/env python3
"""phoned's native-call queue (host.c nq_* / nc_*) and the clients (fbcode.h fb_native, client.c phone_native) against a
fake control block and caves, over UDP on a port of its own. Run from the repo root: python3 tests/native_test.py"""
import os, socket, subprocess, sys
s = open('sdk/runtime/host.c').read()
host = s[s.index('// ---- native calls (PH_NATIVE)'):s.index('// ---- data space for payloads')]
c = open('sdk/runtime/client.c').read()
client = c[c.index('static uint32_t g_caps; static int g_capsknown;   // (tentative'):c.index('// ---- values: the latest of each')]
with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as t:   # a free port for this run's "phoned"
    t.bind(('127.0.0.1', 0)); port = t.getsockname()[1]
os.makedirs('tests/build', exist_ok=True)
open('tests/build/native_test.c', 'w').write(open('tests/native_test.c').read().replace('/*@HOST@*/', host).replace('/*@CLIENT@*/', client))
subprocess.check_call(['cc', '-O1', '-Wall', '-Werror', '-Wno-unused-function', '-Wno-misleading-indentation', '-DPH_PORT=%d' % port, '-Isdk/runtime', '-o', 'tests/build/native_test',
                       'tests/build/native_test.c', '-pthread'])
sys.exit(subprocess.call(['tests/build/native_test']))
