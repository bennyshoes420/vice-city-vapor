#!/usr/bin/env python3
"""phoned replacing a running payload whose app.elf changed: payload_update_test.c with host.c's payload_update. Run from the repo root."""
import os, subprocess, sys
s = open('sdk/runtime/host.c').read(); u = open('sdk/runtime/fbutil.h').read()
fbu = u[u.index('// a whole file, NUL-terminated'):u.index('// A payload already running')]
fbu += u[u.index('// <dir>/started:'):u.index('// Build stamps:')]
ln = s[s.index('static struct launch {'):]; ln = ln[:ln.index('\n') + 1]
body = s[s.index("// An update: a payload's app.elf changed"):s.index('static int payload_once')]
c = open('tests/payload_update_test.c').read().replace('/*@FBUTIL@*/', fbu).replace('/*@LAUNCH@*/', ln).replace('/*@BODY@*/', body)
os.makedirs('tests/build', exist_ok=True); open('tests/build/payload_update_test.c', 'w').write(c)
subprocess.check_call(['cc', '-O1', '-Wall', '-Wno-unused-function', '-Wno-unused-result', '-Wno-unused-variable', '-Wno-misleading-indentation', '-Isdk/runtime', '-o', 'tests/build/payload_update_test', 'tests/build/payload_update_test.c'])
sys.exit(subprocess.call(['tests/build/payload_update_test']))
