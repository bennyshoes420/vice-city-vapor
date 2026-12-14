#!/usr/bin/env python3
"""RAGE RBF0 reader -> indented text. (idx,type) pairs; (ff,ff) close, (fd,ff) bytes, (fb,ff) header u16."""
import struct, sys
def parse(b):
    assert b[:4] == b'RBF0'; p = 4; names = []; out = []; depth = 0
    def u16():
        nonlocal p; v = struct.unpack_from('<H', b, p)[0]; p += 2; return v
    while p < len(b):
        i, t = b[p], b[p+1]; p += 2
        if (i, t) == (0xff, 0xff): depth -= 1; continue
        if (i, t) == (0xfd, 0xff):
            n = struct.unpack_from('<I', b, p)[0]; p += 4; v = b[p:p+n]; p += n
            out.append('  '*depth + '= ' + repr(v.rstrip(b'\0').decode('latin1'))); continue
        if (i, t) == (0xfb, 0xff): out.append('  '*depth + '# hdr %d' % u16()); continue
        if i == len(names): n = u16(); names.append(b[p:p+n].decode('latin1')); p += n
        name = names[i]
        if t == 0:
            h = b[p:p+6]; p += 6; out.append('  '*depth + '<%s>%s' % (name, '' if h == bytes(6) else ' hdr=' + h.hex())); depth += 1
        elif t == 0x60: n = u16(); out.append('  '*depth + '@%s=%r' % (name, b[p:p+n].decode('latin1'))); p += n
        elif t == 0x10: out.append('  '*depth + '@%s=0x%x' % (name, struct.unpack_from('<Q', b, p)[0])); p += 8
        elif t == 0x20: out.append('  '*depth + '@%s=true' % name)
        elif t == 0x30: out.append('  '*depth + '@%s=false' % name)
        elif t == 0x40: out.append('  '*depth + '@%s=%g' % (name, struct.unpack_from('<d', b, p)[0])); p += 8
        elif t == 0x50: out.append('  '*depth + '@%s=%s' % (name, struct.unpack_from('<3d', b, p))); p += 24
        else: out.append('  '*depth + '?? %s type %02x at %x' % (name, t, p)); break
    return out
if __name__ == '__main__':
    print('\n'.join(parse(open(sys.argv[1], 'rb').read())))
