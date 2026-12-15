#!/usr/bin/env python3
"""The shared table of game addresses (sdk/game/<content version>.txt): build phoned's copy, check the files, and (for
maintainers, with the game's own eboot.bin) fill in or verify the bytes. See docs/internals.md "Game addresses".

  gametable.py header OUT.h sdk/game/*.txt        phoned's built-in tables (sdk/Makefile)
  gametable.py check sdk/game/*.txt               format, names, and that each @site's bytes refer to its address
  gametable.py verify EBOOT sdk/game/V.txt        every entry's bytes against the game build's eboot.bin
  gametable.py add EBOOT sdk/game/V.txt NAME ADDR [NAME ADDR ...]
                                                  new entries: their bytes from the eboot; writable data gets the first
                                                  instruction that refers to it as its @site (needs python capstone)

A line: NAME ADDRESS BYTES, or NAME ADDRESS @SITE BYTES; BYTES = 32 hex digits, the first 16 bytes at ADDRESS (code,
read-only data) or at SITE (writable data: its bytes change while the game runs, so phoned checks an instruction that
refers to it instead). '#' starts a comment.
Only these 16-byte signatures come from the game: never put more of its files in the repo.
"""
import os
import re
import struct
import sys

BASE = 0x400000   # the eboot's load address in the game process
LINE = re.compile(r'^([A-Z][A-Z0-9_]{0,47})\s+0x([0-9a-fA-F]+)\s+(?:@0x([0-9a-fA-F]+)\s+)?([0-9a-fA-F]{32})$')


def parse(path):
    """[(name, addr, site or 0, bytes)]; raises ValueError naming the line."""
    out, seen = [], set()
    for n, raw in enumerate(open(path, encoding='utf-8'), 1):
        line = raw.split('#', 1)[0].strip()
        if not line:
            continue
        m = LINE.match(line)
        if not m:
            raise ValueError('%s:%d: not NAME 0xADDRESS [@0xSITE] BYTES: %s' % (path, n, raw.rstrip()))
        name = m.group(1)
        if name in seen:
            raise ValueError('%s:%d: %s twice' % (path, n, name))
        seen.add(name)
        out.append((name, int(m.group(2), 16), int(m.group(3), 16) if m.group(3) else 0, bytes.fromhex(m.group(4))))
    return out


def refers(site, b, addr):
    """b (16 bytes at site) holds a rip-relative disp32 that resolves to addr (the instruction ending 0-4 bytes after it)."""
    for i in range(len(b) - 3):
        d = struct.unpack_from('<i', b, i)[0]
        for imm in (0, 1, 2, 4):
            if i + 4 + imm <= len(b) and site + i + 4 + imm + d == addr:
                return True
    return False


def version_of(path):
    v = os.path.splitext(os.path.basename(path))[0]
    if not re.match(r'^\d\d\.\d\d\d\.\d\d\d$', v):
        raise ValueError('%s: name it after the game\'s content version (01.002.001.txt)' % path)
    return v


def check(paths):
    for p in paths:
        version_of(p)
        for name, addr, site, b in parse(p):
            if site and not refers(site, b, addr):
                raise ValueError('%s: %s: the bytes at @%#x don\'t refer to %#x' % (p, name, site, addr))
    return 0


def header(out, paths):
    lines = ['// made by sdk/tools/gametable.py from sdk/game/*.txt: the game address tables phoned checks and hands out',
             'struct gsym { const char *name; uint64_t addr, site; uint8_t b[16]; };']
    tabs = []
    for i, p in enumerate(sorted(paths)):
        v = version_of(p)
        rows = parse(p)
        lines.append('static const struct gsym GSYM_%d[] = {' % i)
        for name, addr, site, b in rows:
            lines.append('    {"%s", %#x, %#x, {%s}},' % (name, addr, site, ','.join('0x%02x' % x for x in b)))
        lines.append('};')
        tabs.append('    {"%s", GSYM_%d, %d},' % (v, i, len(rows)))
    lines += ['static const struct { const char *version; const struct gsym *t; int n; } GSYM_TABLES[] = {'] + tabs + ['};', '']
    text = '\n'.join(lines)
    if not os.path.exists(out) or open(out).read() != text:
        open(out, 'w').write(text)
    return 0


# ---- the game's eboot.bin (a SELF): its segments, by game address ----
class Eboot:
    def __init__(self, path):
        self.f = open(path, 'rb')
        h = self.f.read(0x20)
        if h[:4] != bytes.fromhex('4f153d1d'):
            raise ValueError('%s: not a SELF eboot' % path)
        n = struct.unpack_from('<H', h, 0x18)[0]
        ents = [struct.unpack('<QQQQ', self.f.read(0x20)) for _ in range(n)]
        eh = 0x20 + n * 0x20
        self.f.seek(eh)
        e = self.f.read(0x40)
        phoff, phnum = struct.unpack_from('<Q', e, 0x20)[0], struct.unpack_from('<H', e, 0x38)[0]
        self.f.seek(eh + phoff)
        ph = [struct.unpack('<IIQQQQQQ', self.f.read(0x38)) for _ in range(phnum)]
        self.segs = []   # (game va, file size, mem size, offset in the SELF, flags)
        for props, off, fsz, msz in ents:
            p = ph[(props >> 20) & 0xfff]
            if props & 0x800 and p[0] == 1:
                if props & 0xa:
                    raise ValueError('%s: encrypted or compressed segments: use a decrypted eboot' % path)
                self.segs.append((p[3] + BASE, p[5], p[6], off, p[1]))

    def seg(self, va):
        for s in self.segs:
            if s[0] <= va < s[0] + s[2]:
                return s
        return None

    def read(self, va, n):
        s = self.seg(va)
        if not s or va + n > s[0] + s[1]:
            raise ValueError('%#x: not in the file' % va)
        self.f.seek(s[3] + va - s[0])
        return self.f.read(n)

    def writable(self, va):
        s = self.seg(va)
        return s is None or bool(s[4] & 2) or va >= s[0] + s[1]

    def code(self):
        return [s for s in self.segs if s[4] & 1]

    def find_refs(self, addrs):
        """{addr: (address, first 16 bytes) of the first instruction that refers to it rip-relative} (needs numpy, capstone)"""
        import capstone
        import numpy as np
        md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
        md.detail = True
        want, found = np.array(sorted(set(addrs)), dtype=np.int64), {}
        for va0, fsz, _, off, _ in self.code():
            step = 1 << 24
            for start in range(0, fsz, step):
                self.f.seek(off + start)
                buf = self.f.read(min(step + 16, fsz - start))
                u = np.frombuffer(buf, dtype=np.uint8).astype(np.int64)
                d = (u[:-3] | u[1:-2] << 8 | u[2:-1] << 16 | u[3:] << 24)
                d = np.where(d >= 1 << 31, d - (1 << 32), d) + np.arange(len(d), dtype=np.int64) + va0 + start + 4
                for imm in (0, 1, 2, 4):
                    for i in np.nonzero(np.isin(d + imm, want))[0]:
                        addr = int(d[i] + imm)
                        if addr in found:
                            continue
                        va = va0 + start + int(i)
                        for back in range(1, 12):   # the instruction the disp32 belongs to
                            ins = next(md.disasm(buf[i - back:i - back + 16], va - back, 1), None) if i >= back else None
                            if ins and ins.size >= back + 4 + imm and any(
                                    o.type == capstone.x86.X86_OP_MEM and o.mem.base == capstone.x86.X86_REG_RIP and
                                    ins.address + ins.size + o.mem.disp == addr for o in ins.operands):
                                found[addr] = (ins.address, self.read(ins.address, 16)); break
        return found


def verify(eboot, path):
    e, bad = Eboot(eboot), 0
    for name, addr, site, b in parse(path):
        at = site or addr
        if e.read(at, 16) != b:
            print('%s: the bytes at %#x differ' % (name, at)); bad += 1
        elif not site and e.writable(addr):
            print('%s: %#x is writable data: give it an @site' % (name, addr)); bad += 1
    print('%s: %d entries, %d bad' % (path, len(parse(path)), bad))
    return 1 if bad else 0


def add(eboot, path, pairs):
    e, have = Eboot(eboot), {r[0] for r in parse(path)}
    data = [int(a, 16) for a in pairs[1::2] if e.writable(int(a, 16))]
    refs = e.find_refs(data) if data else {}
    with open(path, 'a', encoding='utf-8') as f:
        for name, a in zip(pairs[::2], pairs[1::2]):
            addr = int(a, 16)
            if name in have:
                print('%s: already there' % name); continue
            if e.writable(addr):
                r = refs.get(addr)
                if not r:
                    print('%s %#x: writable data with no instruction referring to it: left out' % (name, addr)); continue
                f.write('%-34s %-11s %-12s %s\n' % (name, '%#x' % addr, '@%#x' % r[0], r[1].hex()))
            else:
                f.write('%-34s %-11s %-12s %s\n' % (name, '%#x' % addr, '', e.read(addr, 16).hex()))
            have.add(name); print('%s %#x: added' % (name, addr))
    parse(path)
    return 0


def main(argv):
    if len(argv) >= 3 and argv[1] == 'header':
        return header(argv[2], argv[3:])
    if len(argv) >= 2 and argv[1] == 'check':
        return check(argv[2:])
    if len(argv) == 4 and argv[1] == 'verify':
        return verify(argv[2], argv[3])
    if len(argv) >= 6 and argv[1] == 'add' and len(argv) % 2 == 0:
        return add(argv[2], argv[3], argv[4:])
    print(__doc__)
    return 2


if __name__ == '__main__':
    try:
        sys.exit(main(sys.argv))
    except ValueError as x:
        print(x)
        sys.exit(1)
