#!/usr/bin/env python3
"""Cleanroom audit: which bytes of our build output also occur in the game's UI files.

usage: audit.py [--min-text N] [--min-bin N] [--report] FILE...
  FILE: built screens (*.rbf). The framework's edit programs are checked by make check (their fragments). The game's extracted UI files (GTA6_UI_DIR) are the reference;
  nothing of them is written anywhere.

A run is a stretch of the output that occurs verbatim in a game file (found with an index of 8-byte grams, then grown
byte by byte against the game file it came from). Runs that are only the RBF format's own vocabulary are allowed:
  - the name table (element, attribute and type names: rage__fwui*, LayoutParams, ...) and identifier-like string
    values (COLOR_*, WIDGET_*, HALIGN_*: enum names the format reads), as parsed from the output itself
  - the format's fixed encodings (structure headers, the end mark, small ints, 0.0 / 1.0)
  - the entries of tools/audit_allow.txt (each with its reason)
Everything else fails: text runs of --min-text bytes (default 16) or more, binary runs of --min-bin (default 8)."""
import os, re, struct, sys, bisect
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', 'layout'))
from phonekit.game import D

def grams(b):
    """sorted unique 8-byte grams (as ints) of b"""
    import numpy as np
    if len(b) < 8: return np.zeros(0, dtype=np.uint64)
    a = np.frombuffer(b, dtype=np.uint8)
    v = np.zeros(len(b) - 7, dtype=np.uint64)
    for k in range(8): v |= a[k:len(b) - 7 + k].astype(np.uint64) << np.uint64(8 * k)
    return np.unique(v)

_IDX = None
def index():
    """(all game grams sorted, the files) - built once per run from GTA6_UI_DIR"""
    global _IDX
    if _IDX is None:
        import numpy as np
        files = sorted(f for f in os.listdir(D) if f.endswith('.zmt'))
        if not files: raise SystemExit('no game UI files in %s (GTA6_UI_DIR)' % D)
        data = [open(os.path.join(D, f), 'rb').read() for f in files]
        g = np.unique(np.concatenate([grams(b) for b in data]))
        _IDX = (g, data)
    return _IDX

def runs(b):
    """[(start, end)] stretches of b whose every 8-gram occurs in the game files (merged)"""
    import numpy as np
    g, _ = index()
    if len(b) < 8: return []
    a = np.frombuffer(b, dtype=np.uint8)
    v = np.zeros(len(b) - 7, dtype=np.uint64)
    for k in range(8): v |= a[k:len(b) - 7 + k].astype(np.uint64) << np.uint64(8 * k)
    i = np.searchsorted(g, v); i[i >= len(g)] = 0; hit = g[i] == v
    out = []; s = None
    for p, h in enumerate(hit):
        if h and s is None: s = p
        if not h and s is not None: out.append((s, p - 1 + 8)); s = None
    if s is not None: out.append((s, len(b)))
    return out

# ---- the format's own vocabulary, from the output itself ----
IDENT = re.compile(rb"^[A-Za-z_^][A-Za-z0-9_.:$ ^/-]*\x00?$")
def vocab(b):
    """byte ranges of b that are RBF vocabulary: name-table entries (with their 2+2 byte refs), identifier strings,
    structure headers and end marks, fixed-size scalars"""
    ok = bytearray(len(b))
    def mark(s, e): ok[s:e] = b'\x01' * (e - s)
    if b[:4] != b'RBF0': return ok
    mark(0, 4); p = 4; names = 0
    while p < len(b):
        i, t = b[p], b[p + 1]; q = p; p += 2
        if (i, t) == (0xff, 0xff): mark(q, p); continue
        if (i, t) == (0xfd, 0xff):
            n = struct.unpack_from('<I', b, p)[0]; s = b[p + 4:p + 4 + n]
            if IDENT.match(s): mark(q, p + 4 + n)
            else: mark(q, p + 4)
            p += 4 + n; continue
        if (i, t) == (0xfb, 0xff): mark(q, p + 2); p += 2; continue
        if i == names: n = struct.unpack_from('<H', b, p)[0]; p += 2 + n; names += 1
        mark(q, p)
        if t == 0: mark(p, p + 6); p += 6; continue
        if t == 0x60:
            n = struct.unpack_from('<H', b, p)[0]; s = b[p + 2:p + 2 + n]
            mark(p, p + 2)
            if IDENT.match(s): mark(p + 2, p + 2 + n)
            p += 2 + n
        elif t in (0x10, 0x40): mark(p, p + 8); p += 8      # one number: no expression of its own
        elif t == 0x50: mark(p, p + 24); p += 24
        elif t in (0x20, 0x30): pass
        else: break
    return ok

def allowlist():
    p = os.path.join(HERE, 'audit_allow.txt'); out = []
    if os.path.exists(p):
        for l in open(p, encoding='utf-8'):
            l = l.split('#', 1)[0].strip()
            if l: out.append(bytes.fromhex(l) if re.fullmatch(r'[0-9a-fA-F]+', l) else l.encode('latin1'))
    return out

def is_text(s): return sum(32 <= c < 127 for c in s) >= 0.8 * len(s)

def check(b, name, min_text=16, min_bin=8, report=False, ours=None):
    """findings for RBF file b: (start, end, bytes) of game runs not covered by vocabulary or the allowlist.
    ours: a mask of b's bytes we ship (an edited file: its LIT bytes; COPY bytes are the console's own); None = all"""
    voc = vocab(b)
    if ours is not None: voc = bytearray(1 if (v or not o) else 0 for v, o in zip(voc, ours))
    allow = allowlist(); bad = []
    for s, e in runs(b):
        # the stretch less the vocabulary (and the console's own bytes): what's left must be shorter than the threshold
        cur = None; parts = []
        for p in range(s, e):
            v = voc[p]
            if not v and cur is None: cur = p
            if v and cur is not None: parts.append((cur, p)); cur = None
        if cur is not None: parts.append((cur, e))
        for ps, pe in parts:
            seg = b[ps:pe]
            if any(a in seg and len(seg) <= len(a) + 8 for a in allow): continue
            if len(seg) >= (min_text if is_text(seg) else min_bin): bad.append((ps, pe, seg))
    if report:
        for ps, pe, seg in bad: print('  %s +%x %d bytes: %r' % (name, ps, pe - ps, seg[:64]))
    return bad

if __name__ == '__main__':
    a = sys.argv[1:]; mt, mb, rep = 16, 8, False
    while a and a[0].startswith('--'):
        o = a.pop(0)
        if o == '--min-text': mt = int(a.pop(0))
        elif o == '--min-bin': mb = int(a.pop(0))
        elif o == '--report': rep = True
    total = 0
    for f in a:
        b = open(f, 'rb').read()
        bad = check(b, os.path.basename(f), mt, mb, rep)
        print('%-40s %7d bytes: %d game run(s), %d bytes' % (os.path.basename(f), len(b), len(bad), sum(e - s for s, e, _ in bad)))
        total += len(bad)
    sys.exit(1 if total else 0)
