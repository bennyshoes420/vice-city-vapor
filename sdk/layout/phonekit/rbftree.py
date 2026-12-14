#!/usr/bin/env python3
"""RAGE RBF0 <-> tree. Nodes: ['S', name, hdr(6 bytes), children] | ['A', name, type, raw] | ['B', bytes]"""
import struct
def parse(b):
    assert b[:4] == b'RBF0'; p = 4; names = []; root = ['S', None, b'', []]; stack = [root]; top = None
    while p < len(b):
        i, t = b[p], b[p+1]; p += 2
        if (i, t) == (0xff, 0xff): stack.pop(); continue
        if (i, t) == (0xfd, 0xff):
            n = struct.unpack_from('<I', b, p)[0]; p += 4; stack[-1][3].append(['B', b[p:p+n]]); p += n; continue
        if (i, t) == (0xfb, 0xff): top = struct.unpack_from('<H', b, p)[0]; p += 2; continue
        if i == len(names): n = struct.unpack_from('<H', b, p)[0]; p += 2; names.append(b[p:p+n].decode('latin1')); p += n
        name = names[i]
        if t == 0:
            node = ['S', name, b[p:p+6], []]; p += 6; stack[-1][3].append(node); stack.append(node)
        else:
            if t == 0x60: n = struct.unpack_from('<H', b, p)[0]; raw = b[p:p+2+n]; p += 2 + n
            elif t in (0x10, 0x40): raw = b[p:p+8]; p += 8
            elif t == 0x50: raw = b[p:p+24]; p += 24
            elif t in (0x20, 0x30): raw = b''
            else: raise ValueError('type %x at %x' % (t, p))
            stack[-1][3].append(['A', name, t, raw])
    return top, root[3]
def serialize(top, nodes):
    out = bytearray(b'RBF0'); names = {}
    if top is not None: out += b'\xfb\xff' + struct.pack('<H', top)
    def ref(name, t):
        if name in names: out.extend(bytes([names[name], t]))
        else:
            i = len(names); assert i < 0xfb; names[name] = i
            out.extend(bytes([i, t])); out.extend(struct.pack('<H', len(name))); out.extend(name.encode('latin1'))
    def emit(n):
        if n[0] == 'S':
            ref(n[1], 0); out.extend(n[2])
            for c in n[3]: emit(c)
            out.extend(b'\xff\xff')
        elif n[0] == 'A': ref(n[1], n[2]); out.extend(n[3])
        else: out.extend(b'\xfd\xff' + struct.pack('<I', len(n[1]))); out.extend(n[1])
    for n in nodes: emit(n)
    return bytes(out)
# builders
def S(name, *children, hdr=None):
    nattr = sum(1 for c in children if c[0] == 'A' and c[2] == 0x60)
    return ['S', name, hdr if hdr is not None else b'\0\0\0\0' + struct.pack('<H', nattr), list(children)]
def STR(s): return ['B', s.encode('latin1') + b'\0']
def AS(name, s): return ['A', name, 0x60, struct.pack('<H', len(s)) + s.encode('latin1')]
def AI(name, v): return ['A', name, 0x10, struct.pack('<q', v)]
def AD(name, v): return ['A', name, 0x40, struct.pack('<d', v)]
def AB(name, v): return ['A', name, 0x20 if v else 0x30, b'']
def VAL(node, name):   # S node with a single string child
    return S(name, STR(node))
