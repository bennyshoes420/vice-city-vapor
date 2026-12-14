#!/usr/bin/env python3
"""List rows (ui.list_view): phoned's row section (host.c "list rows") against a fake control block, row objects and
always-on hook, the client's phone_list_* / send_rows, and the layout side (requirement, caps, bindings). Run from the
repo root: python3 tests/list_rows_test.py"""
import os, subprocess, sys
s = open('sdk/runtime/host.c').read()
host = s[s.index('// ---- list rows (PH_ROW'):s.index('// ---- home screen pages')]
c = open('sdk/runtime/client.c').read()
client = (c[c.index('// ---- list rows (ui.list_view)'):c.index('static double g_acked')] +
          [l for l in c.splitlines() if l.startswith('int phone_lists_supported')][0] + '\n' +
          c[c.index('static void send_rows(int all)'):c.index('int sceUserServiceInitialize(void *)')])
os.makedirs('tests/build', exist_ok=True)
open('tests/build/list_rows_test.c', 'w').write(open('tests/list_rows_test.c').read().replace('/*@HOST@*/', host).replace('/*@CLIENT@*/', client))
subprocess.check_call(['cc', '-O1', '-Wall', '-Werror', '-Wno-unused-function', '-Wno-misleading-indentation', '-Isdk/runtime',
                       '-o', 'tests/build/list_rows_test', 'tests/build/list_rows_test.c'])
if subprocess.call(['tests/build/list_rows_test']): sys.exit(1)

# ---- the layout side ----
sys.path.insert(0, 'sdk/layout')
import importlib, phonekit.ui as ui
def fresh():
    importlib.reload(ui); return ui
u = fresh()
lv = u.list_view('Songs', rows=12, icons=('a', 'b'), value='time', empty='Nothing here')
assert u.ROWS and all(u.ROWS.values()), 'a list_view registers a required list'
assert u.ROW(3, 'title') == 'PhoneRow3._widgetHeaderRawText', u.ROW(3, 'title')
try:
    u.list_view('Two'); raise SystemExit('FAIL: a second list_view was allowed')
except AssertionError: pass
u = fresh(); u.list_view('Soft', rows=4, required=False)
assert not any(u.ROWS.values()), 'required=False: no requirement'
try:
    u = fresh(); u.list_view('Big', rows=33); raise SystemExit('FAIL: 33 rows allowed')
except AssertionError: pass
print('list rows (layout): ok')
