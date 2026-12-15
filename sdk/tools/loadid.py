#!/usr/bin/env python3
"""Name the files in phoned.log (the load cave records every UI file the game parses) 'load <size> <head16 hex> <tail8 hex>' lines from the extracted game UI files.
usage: loadid.py <phoned.log> [since HH:MM:SS]"""
import os, re, sys, glob
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '../layout'))
from phonekit.game import D
from phonekit.picture import key
idx = {}
for p in glob.glob(os.path.join(D, '*.zmt')):
    b = open(p, 'rb').read(); idx.setdefault((len(b), b[:16].hex(), b[-8:].hex()), []).append(os.path.basename(p)[:16])
names = {}
for src in glob.glob(os.path.expanduser('~/.cache/tmp/gta6x/*.txt')) + glob.glob(os.path.join(D, '*.zmt')):
    try: data = open(src, 'rb').read()
    except Exception: continue
    for m in re.findall(rb'[a-z0-9_]+(?:/[a-z0-9_]+)+', data):
        n = m.decode(); names['%016x' % key(n)] = n
lines = open(sys.argv[1], errors='replace').read().splitlines()
since = sys.argv[2] if len(sys.argv) > 2 else ''
for l in lines:
    if l[:8] < since: continue
    m = re.match(r'(\S+) load (\d+) ([0-9a-f]{32}) ([0-9a-f]{16})', l)
    if not m: 
        if any(k in l for k in ('armed', 'swapped', 'page', 'app screen', 'event')): print(l)
        continue
    t, size, head, tail = m.group(1), int(m.group(2)), m.group(3), m.group(4)
    hits = idx.get((size, head, tail), [])
    print('%s load %6d  %s' % (t, size, ', '.join(names.get(h, h) for h in hits) or '(not in the UI extract: ours or another archive)'))
