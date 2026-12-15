"""Game UI files (RBF0 trees) and helpers to find and edit nodes in them.

Tree nodes (rbftree): ['S', name, hdr, children] structure | ['A', name, type, raw] attribute | ['B', bytes] text.
The extracted game UI files (*.zmt, named by hash) are read from GTA6_UI_DIR; nothing from them is ever committed."""
import copy, os, struct
from .rbftree import parse, serialize, S, STR

D = os.environ.get('GTA6_UI_DIR', '')

# game files the SDK edits or copies parts from (hash = file name in the extract)
F_LAUNCHER = '9645f8a2a96c09f2'   # phone/phone_launcher: flow states (one per app)
F_HOME     = 'f1a2138fa194fa06'   # phone/app_homescreen/homescreen_main: home screen (grid, widgets, hotkeys)
F_TILE     = 'eee9f6b752ffb582'   # phone/app_homescreen/controls/app_tile: one grid entry (prefab)
F_SANDBOX  = 'a7e0bb0b4392d007'   # phone/app_sandbox/app_sandbox_main: the game's unused dev app screen = our app screen
F_SETTINGS = '3c13ed7fd35feb47'   # a settings menu: template of a selectable with a FlowOp
F_SBFLOW   = '0861b947236de705'   # phone/app_sandbox/flow/app_sandbox: the dev app's flow (its scene-host state)
F_WHEEL    = 'ae8f01115020c245'   # weapon-wheel media player: binding templates (ms -> m:ss converter)

# ---- provenance: every node read from a game file is a G (a list that remembers the file); copies stay G ----
# (copy.deepcopy keeps the class and its src). Nodes our own builders make are plain lists. The cleanroom checks use
# it: an app screen must hold no G node at all. (The framework's edits never load a game file: phonekit.edits.)
class G(list):
    src = None
def _tag(nodes, h):
    for i, n in enumerate(nodes):
        g = G(n); g.src = h; nodes[i] = g
        if g[0] == 'S': _tag(g[3], h)
        elif g[0] in ('A', 'B'): pass
    return nodes
def game_nodes(nodes, acc=None):
    """[(node, src)] of the G nodes in a tree (their files)"""
    acc = [] if acc is None else acc
    for n in nodes:
        if isinstance(n, G): acc.append((n, n.src))
        if n[0] == 'S': game_nodes(n[3], acc)
    return acc

_cache = {}
def load(h):
    """Parsed (top, tree) of game file h (a fresh copy every call: edit freely). Its nodes are G (provenance)."""
    if h not in _cache:
        p = os.path.join(D, h + '.zmt')
        if not os.path.exists(p): raise SystemExit('game UI file %s not found: set GTA6_UI_DIR to the extracted UI files (*.zmt)' % p)
        _cache[h] = open(p, 'rb').read()
    top, t = parse(_cache[h]); return top, _tag(t, h)
def original(h): load(h); return _cache[h]

def joaat(s):
    h = 0
    for c in s.encode():
        h = (h + c) & 0xffffffff; h = (h + (h << 10)) & 0xffffffff; h ^= h >> 6
    h = (h + (h << 3)) & 0xffffffff; h ^= h >> 11; h = (h + (h << 15)) & 0xffffffff; return h

# ---- reading ----
def kids(n, name): return [c for c in n[3] if c[0] == 'S' and c[1] == name]
def kid(n, name):
    k = kids(n, name); assert len(k) == 1, (name, len(k)); return k[0]
def text(n): b = [c for c in n[3] if c[0] == 'B']; return b[0][1].rstrip(b'\0').decode('latin1') if b else None
def attr(n, name):
    for c in n[3]:
        if c[0] == 'A' and c[1] == name and c[2] == 0x60: return c[3][2:].decode('latin1')
def find(nodes, pred, acc=None):
    acc = [] if acc is None else acc
    for n in nodes:
        if n[0] == 'S':
            if pred(n): acc.append(n)
            find(n[3], pred, acc)
    return acc
def by_id(nodes, ident):
    r = find(nodes, lambda n: n[1] == 'Item' and any(c[0] == 'S' and c[1] == 'ID' and text(c) == ident for c in n[3]))
    assert len(r) == 1, (ident, len(r)); return r[0]
def named(nodes, name):
    """The one element (Item) whose Name is `name`."""
    r = find(nodes, lambda n: n[1] == 'Item' and any(c[0] == 'S' and c[1] == 'Name' and text(c) == name for c in n[3]))
    assert len(r) == 1, (name, len(r)); return r[0]
def behaviors(n): return kid(kid(n, 'BehaviorSet'), 'Behaviors')
def beh(n, name):
    r = [i for i in kids(behaviors(n), 'Item') if kids(i, 'Name') and text(kid(i, 'Name')) == name]; assert len(r) == 1, name; return r[0]

# ---- editing ----
def set_text(n, s):
    for c in n[3]:
        if c[0] == 'B': c[1] = s.encode('latin1') + b'\0'; return
    raise KeyError
def set_attr(n, name, s):
    for c in n[3]:
        if c[0] == 'A' and c[1] == name: c[3] = struct.pack('<H', len(s)) + s.encode('latin1'); return
    raise KeyError(name)
def set_int(n, name, v):
    for c in n[3]:
        if c[0] == 'A' and c[1] == name: assert c[2] == 0x10, c[2]; c[3] = struct.pack('<q', v); return
    raise KeyError(name)
def set_bool(n, name, v):
    """bool attribute: type 0x20 = true, 0x30 = false (no payload); added before Name if missing."""
    for c in n[3]:
        if c[0] == 'A' and c[1] == name: c[2] = 0x20 if v else 0x30; return
    insert_before(n, 'Name', ['A', name, 0x20 if v else 0x30, b''])
def drop(n, *names): n[3] = [c for c in n[3] if not (c[0] == 'S' and c[1] in names)]
def insert_before(n, before, node):
    i = [k for k, c in enumerate(n[3]) if c[1] == before][0]; n[3].insert(i, node)
def replace_op(b, node):
    """Replace a behavior's ScriptEventOp (what it does) with `node` (e.g. a FlowOp)."""
    i = [k for k, c in enumerate(b[3]) if c[0] == 'S' and c[1] in ('ScriptEventOp', 'FlowOp')][0]; b[3][i] = node
def raw_text(n, s):
    """UIText: show the literal text s (drops its data binding)."""
    drop(n, 'BindingSet', 'Text', 'RawText'); insert_before(n, 'Style', S('RawText', STR(s)))

def flowop(link):
    """FlowOp node that follows flow link `link` (e.g. 'exit_app', or an app's 'to_app_<slug>')."""
    return S('FlowOp', S('Link', STR(link)))
