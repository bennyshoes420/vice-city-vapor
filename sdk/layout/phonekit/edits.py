"""Edit programs: how the framework changes a game UI file, written against element names instead of the file's bytes.

The program is built in Python without the game's files (Prog / Ref below) and shipped in the host. The host runs it on
the console (runtime/edit.c) against the original the game is loading, and hands the game the result. apply() here is
the same interpreter in Python, for checking against an original when one is at hand.

Registers hold nodes (r0: the file's root). Our own subtrees travel as fragments: RBF0 streams of one node, our bytes.
Any lookup that doesn't find exactly what it expects fails the whole program: the game then keeps its own file.

Encoding: b'FBE1' u32 length, then ops. str = u16 length + bytes, raw = u16 length + bytes,
X (a node to insert) = u8 0 + u8 register, or u8 1 + u32 length + fragment."""
import copy, struct
from .rbftree import parse, serialize

NAMED, BYID, KID, KIDN, GETA, BEH, CLONE = 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07
SETTEXT, SETA, SETA_ALL, SETATYPE_ALL, SETBOOL, RENAME, SETRAW = 0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16
DROP, DROPA, KEEPNAMED = 0x20, 0x21, 0x22
APPEND, INSERT, INSBEFORE, INSAFTER, REPLACEOP, REPLACEKID, SETKIDS = 0x30, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36
CHECKTEXT = 0x40
MAXREG = 255

def _s(x): b = x.encode('latin1'); return struct.pack('<H', len(b)) + b
def _raw(x): return struct.pack('<H', len(x)) + x

class Prog:
    def __init__(self):
        self.code = bytearray(); self.nreg = 1; self.frags = []
        self.root = Ref(self, 0)
    def _new(self):
        r = Ref(self, self.nreg); self.nreg += 1; assert self.nreg <= MAXREG, 'too many registers'; return r
    def _x(self, x):
        if isinstance(x, Ref): return bytes([0, x.r])
        f = serialize(None, [x]); self.frags.append(f); return b'\1' + struct.pack('<I', len(f)) + f
    def emit(self, op, *parts): self.code += bytes([op]) + b''.join(parts)
    def bytes(self): return b'FBE1' + struct.pack('<I', len(self.code)) + bytes(self.code)

class Ref:
    """A node the program will find on the console. Methods mirror phonekit.game's helpers."""
    def __init__(self, p, r): self.p, self.r = p, r
    def _get(self, op, *parts):
        d = self.p._new(); self.p.emit(op, bytes([d.r, self.r]), *parts); return d
    def _do(self, op, *parts): self.p.emit(op, bytes([self.r]), *parts); return self
    # finding (each must match exactly one, except kid(name, i): the i-th)
    def named(self, name): return self._get(NAMED, _s(name))          # the Item named `name`: this node or below
    def by_id(self, ident): return self._get(BYID, _s(ident))         # the Item with ID `ident`
    def kid(self, name, i=None):
        return self._get(KID, _s(name)) if i is None else self._get(KIDN, _s(name), struct.pack('<H', i))
    def geta(self, name): return self._get(GETA, _s(name))            # first attribute `name`
    def beh(self, name): return self._get(BEH, _s(name))              # behavior `name` of this element
    def behaviors(self): return self.kid('BehaviorSet').kid('Behaviors')
    def clone(self): return self._get(CLONE)
    # changing
    def set_text(self, s): return self._do(SETTEXT, _s(s))
    def set_a(self, name, raw): return self._do(SETA, _s(name), _raw(raw))               # first attribute `name`
    def set_a_all(self, name, raw): return self._do(SETA_ALL, _s(name), _raw(raw))       # every attribute `name`
    def set_atype_all(self, name, t): return self._do(SETATYPE_ALL, _s(name), bytes([t]))
    def set_bool(self, name, v): return self._do(SETBOOL, _s(name), bytes([1 if v else 0]))
    def set_int(self, name, v): return self.set_a(name, struct.pack('<q', v))
    def set_double(self, name, v): return self.set_a(name, struct.pack('<d', v))
    def rename(self, name): return self._do(RENAME, _s(name))                           # an attribute's name
    def set_raw(self, raw): return self._do(SETRAW, _raw(raw))                           # an attribute's value
    def drop(self, *names):
        for n in names: self._do(DROP, _s(n))
        return self
    def drop_a(self, name): return self._do(DROPA, _s(name))
    def keep_named(self, name): return self._do(KEEPNAMED, _s(name))   # keep only the children named `name`
    def append(self, x): return self._do(APPEND, self.p._x(x))
    def insert(self, i, x): return self._do(INSERT, struct.pack('<H', i), self.p._x(x))
    def insert_before(self, name, x): return self._do(INSBEFORE, _s(name), self.p._x(x))
    def insert_after(self, ref, x): return self._do(INSAFTER, bytes([ref.r]), self.p._x(x))
    def replace_op(self, x): return self._do(REPLACEOP, self.p._x(x))
    def replace_kid(self, name, x): return self._do(REPLACEKID, _s(name), self.p._x(x))
    def set_kids(self, xs): return self._do(SETKIDS, bytes([len(xs)]), *[self.p._x(x) for x in xs])
    def check_text(self, s): return self._do(CHECKTEXT, _s(s))

# ---- the interpreter (the same as runtime/edit.c) ----
class EditError(Exception): pass

def _text(n):
    b = [c for c in n[3] if c[0] == 'B']; return b[0][1].rstrip(b'\0').decode('latin1') if b else None
def _find(n, pred, acc):
    if n[0] == 'S':
        if pred(n): acc.append(n)
        for c in n[3]: _find(c, pred, acc)
    return acc
def _one(r, what):
    if len(r) != 1: raise EditError('%s: %d found' % (what, len(r)))
    return r[0]
def _has(n, child, val): return any(c[0] == 'S' and c[1] == child and _text(c) == val for c in n[3])
def _skids(n, name): return [c for c in n[3] if c[0] == 'S' and c[1] == name]

def apply(prog, orig):
    """The edited file: prog (Prog.bytes()) run on orig (the game's file)."""
    top, t = parse(orig); root = ['S', None, b'', t]
    if prog[:4] != b'FBE1': raise EditError('not an edit program')
    n = struct.unpack_from('<I', prog, 4)[0]; c = prog[8:8 + n]; p = 0; R = [None] * MAXREG; R[0] = root
    def u8():
        nonlocal p; p += 1; return c[p - 1]
    def u16():
        nonlocal p; p += 2; return struct.unpack_from('<H', c, p - 2)[0]
    def s():
        k = u16(); nonlocal p; p += k; return c[p - k:p].decode('latin1')
    def raw():
        k = u16(); nonlocal p; p += k; return bytes(c[p - k:p])
    def x():
        nonlocal p
        if u8() == 0: return R[u8()]
        k = struct.unpack_from('<I', c, p)[0]; p += 4; _, f = parse(bytes(c[p:p + k])); p += k; return f[0]
    def a_of(node, name): return [k for k in node[3] if k[0] == 'A' and k[1] == name]
    while p < len(c):
        op = u8()
        if op in (NAMED, BYID, KID, KIDN, GETA, BEH, CLONE):
            d, src = u8(), u8(); sn = R[src]
            if op == NAMED: name = s(); R[d] = _one(_find(sn, lambda k: k[1] == 'Item' and _has(k, 'Name', name), []), name)
            elif op == BYID: i = s(); R[d] = _one(_find(sn, lambda k: k[1] == 'Item' and _has(k, 'ID', i), []), i)
            elif op == KID: name = s(); R[d] = _one(_skids(sn, name), name)
            elif op == KIDN:
                name = s(); i = u16(); k = _skids(sn, name)
                if i >= len(k): raise EditError('%s[%d]: %d found' % (name, i, len(k)))
                R[d] = k[i]
            elif op == GETA:
                name = s(); a = a_of(sn, name)
                if not a: raise EditError('attribute %s' % name)
                R[d] = a[0]
            elif op == BEH:
                name = s(); bs = _one(_skids(_one(_skids(sn, 'BehaviorSet'), 'BehaviorSet'), 'Behaviors'), 'Behaviors')
                R[d] = _one([k for k in _skids(bs, 'Item') if _has(k, 'Name', name)], 'behavior ' + name)
            else: R[d] = copy.deepcopy(sn)
            continue
        nd = R[u8()]
        if op == SETTEXT:
            v = s(); b = [k for k in nd[3] if k[0] == 'B']
            if not b: raise EditError('no text')
            b[0][1] = v.encode('latin1') + b'\0'
        elif op in (SETA, SETA_ALL):
            name, v = s(), raw(); a = a_of(nd, name)
            if op == SETA:
                if not a: raise EditError('attribute %s' % name)
                a = a[:1]
            for k in a: k[3] = v
        elif op == SETATYPE_ALL:
            name, t_ = s(), u8()
            for k in a_of(nd, name): k[2] = t_
        elif op == SETBOOL:
            name, v = s(), u8(); a = a_of(nd, name)
            if a: a[0][2] = 0x20 if v else 0x30
            else:
                i = [j for j, k in enumerate(nd[3]) if k[0] != 'B' and k[1] == 'Name']
                if not i: raise EditError('no Name to insert %s before' % name)
                nd[3].insert(i[0], ['A', name, 0x20 if v else 0x30, b''])
        elif op == RENAME: nd[1] = s()
        elif op == SETRAW: nd[3] = raw()
        elif op == DROP: name = s(); nd[3] = [k for k in nd[3] if not (k[0] == 'S' and k[1] == name)]
        elif op == DROPA: name = s(); nd[3] = [k for k in nd[3] if not (k[0] == 'A' and k[1] == name)]
        elif op == KEEPNAMED: name = s(); nd[3] = [k for k in nd[3] if k[0] == 'S' and _has(k, 'Name', name)]
        elif op == APPEND: nd[3].append(x())
        elif op == INSERT:
            i = u16(); v = x()
            if i > len(nd[3]): raise EditError('insert at %d of %d' % (i, len(nd[3])))
            nd[3].insert(i, v)
        elif op == INSBEFORE:
            name = s(); v = x(); i = [j for j, k in enumerate(nd[3]) if k[0] != 'B' and k[1] == name]
            if not i: raise EditError('no %s to insert before' % name)
            nd[3].insert(i[0], v)
        elif op == INSAFTER:
            ref = R[u8()]; v = x(); i = [j for j, k in enumerate(nd[3]) if k is ref]
            if not i: raise EditError('insert after: not a child')
            nd[3].insert(i[0] + 1, v)
        elif op == REPLACEOP:
            v = x(); i = [j for j, k in enumerate(nd[3]) if k[0] == 'S' and k[1] in ('ScriptEventOp', 'FlowOp')]
            if not i: raise EditError('no op to replace')
            nd[3][i[0]] = v
        elif op == REPLACEKID:
            name = s(); q = p; v = x(); out = []
            for k in nd[3]:
                if k[0] == 'S' and k[1] == name: out.append(v); p = q; v = x()
                else: out.append(k)
            nd[3] = out
        elif op == SETKIDS: k = u8(); nd[3] = [x() for _ in range(k)]
        elif op == CHECKTEXT:
            v = s()
            if _text(nd) != v: raise EditError('text %r, expected %r' % (_text(nd), v))
        else: raise EditError('op %x' % op)
    return serialize(top, root[3])
