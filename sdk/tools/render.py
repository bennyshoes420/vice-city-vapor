#!/usr/bin/env python3
"""Local preview of a phone app's screen (RAGE fwui screen, RBF0), approximated in HTML.

  python3 render.py <app dir>       # <app>/build/rbf/screen.rbf -> <app>/build/preview/app.html
                                    # (+ app.png if a headless chromium is available); run make in the app first
  python3 render.py --debug         # outline + name every element, hover for type/rect/LayoutParams
  python3 render.py --live <app>    # build the screen in memory from <app>/layout.py (needs the game extract)
  python3 render.py --tree          # also print the laid-out tree (type, name, x/y/w/h in screen units)
  python3 render.py --focus BTN_NEXT | --focus none
  python3 render.py --sample TITLE="Some Song" --sample STATUS="Paused"
  python3 render.py --rows 3         # a ui.list_view with 3 sample rows (default 6; 0: empty)

Source choice: by default the deployed bytes (out2/app_sandbox_main.rbf) are parsed with rbftree.parse. That is the
exact file the console gets, it already contains the surrounding game screen (header grid, scroll viewer) that
app2.build_app() splices into, and it needs neither the game extract nor app2's binding helpers. --live is for
iterating on app2.py without regenerating out2 (it calls gen2.app_screen(), which only reads game files).

Units: one unit = one fwui layout pixel. The phone screen canvas is CANVAS (864 x 1536, 9:16). That size is
measured from the in-game screenshot (the 200/240 px buttons give ~0.375 screenshot px per unit, the screen is
~333 x 573 screenshot px), not read from the game.
"""
import argparse, base64, html, math, os, re, struct, subprocess, sys, time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', 'layout'))
from phonekit.rbftree import parse as rbf_parse  # noqa: E402

# ---------------------------------------------------------------------------------------------------------------------
# STYLE MAP: fwui Style names and COLOR_* names -> look.  Calibrated by eye against the in-game screenshot (scale
# ~0.375 screenshot px per unit; the screenshot is lit green-cyan by the car interior, colours were sampled and
# lightly de-tinted).  Keys:  color  font ('body' = Open Sans, 'condensed' = Open Sans Condensed)  size (units)
# weight  upper (uppercase)  radius (rect corner, units)  alpha.  'guess': how sure the entry is.
#   measured  = size/colour taken from the screenshot of our app (good)
#   guess     = not visible in any screenshot, picked to look plausible
# ---------------------------------------------------------------------------------------------------------------------
STYLE_MAP = {
    # text styles
    'MENU_HEADER':           dict(font='condensed', size=60, weight=700, upper=True, color='#f3effa', guess='measured: width of "JELLYFIN FM"; the real font is a condensed grotesk, Open Sans Condensed stands in'),
    'WIDGET_HEADER_TEXT':    dict(font='body', size=60, weight=700, color='#f5f6f7', guess='measured: "Jailbroken", "Pause" widths'),
    'WIDGET_SUBHEADER_TEXT': dict(font='body', size=54, weight=400, color='#e4e7ea', guess='measured: "Fax Gang", status line widths; colour slightly dimmer than header (by eye)'),
    'MENU_TEXT_NEUTRAL_ENABLED': dict(font='body', size=48, weight=400, color='#f0f0f0', guess='guess'),
    'PHONE_DEFAULT_PARAGRAPH_TEXT': dict(font='body', size=44, weight=400, color='#202024', guess='guess'),
    '_TEXT_DEFAULT':         dict(font='body', size=48, weight=400, color='#ffffff', guess='guess: unknown text style'),
    # rectangle styles
    'WIDGET_BACKGROUND':     dict(color='#5c6269', radius=32, guess='measured colour (card/button grey); radius by eye (~12 screenshot px)'),
    'WIDGET_FOCUS_ADORNMENT': dict(color='#dfe5e8', radius=40, guess='by eye: light ring around the focused "Prev"; drawn filled, PAN_Inner covers the middle'),
    '_RECT_DEFAULT':         dict(color='#808080', radius=0, guess='guess: unknown rect style'),
    # named colours (Color attribute; a Color on an element overrides its Style colour)
    'COLOR_PURPLE':          dict(color='#ae8ad8', guess='measured (header bar)'),
    'COLOR_GRAY_LIGHT':      dict(color='#b9c0c2', guess='measured, de-tinted (screen background reads #9baaab under green light)'),
    'COLOR_WHITE':           dict(color='#f4f1fa', guess='measured-ish (header text is a pale lavender white)'),
    'COLOR_PURE_WHITE':      dict(color='#ffffff', guess='guess'),
    'COLOR_BLACK':           dict(color='#141416', guess='guess'),
    'COLOR_PURE_BLACK':      dict(color='#000000', guess='guess'),
    'COLOR_THEME_ACCENT_PRIMARY': dict(color='#ec8fb7', guess='measured (meter fill, pink)'),
    'COLOR_STROKE_DARK':     dict(color='#22252b', guess='guess; with the meter track @Alpha=64 read as 64% it matches the screenshot track #3a404a'),
    'COLOR_STATE_FOCUS':     dict(color='#dfe5e8', guess='guess (same as WIDGET_FOCUS_ADORNMENT)'),
    'COLOR_BACKGROUND_DARK': dict(color='#1c1d22', guess='guess'),
    'COLOR_BACKGROUND_LIGHT': dict(color='#e9ebee', guess='guess'),
    'COLOR_TEXT_DARK_EMPHASIS_HIGH': dict(color='#1a1a1e', guess='guess'),
    'COLOR_TEXT_LIGHT_EMPHASIS_HIGH': dict(color='#f2f2f2', guess='guess'),
    'COLOR_BACKGROUND_XDARK': dict(color='#0f1013', guess='guess'),
    'COLOR_GRAY_XDARK':      dict(color='#2a2c31', guess='guess'),
    'COLOR_GRAY_XXDARK':     dict(color='#1c1d21', guess='guess'),
    'COLOR_GRAY_MID':        dict(color='#80858d', guess='guess'),
    'COLOR_TEXT_LIGHT_EMPHASIS_LOW': dict(color='#8b9099', guess='guess'),
    'COLOR_TEXT_LIGHT_EMPHASIS_MEDIUM': dict(color='#bcc1c9', guess='guess'),
    'COLOR_VALUE_POSITIVE':       dict(color='#7ec850', guess='guess (a positive green; fruitbasket\'s "Running" is this)'),
    'COLOR_THEME_ACCENT_SECONDARY': dict(color='#78c8ff', guess='Vice Lens palette (light blue)'),
    'COLOR_VALUE_WARNING':        dict(color='#ffc440', guess='Vice Lens palette (amber)'),
    'COLOR_VALUE_NEUTRAL':        dict(color='#ffffff', guess='Vice Lens palette (white)'),
    'COLOR_RED_BRIGHT':           dict(color='#f03c3c', guess='Vice Lens palette (bright red)'),
    'COLOR_VALUE_NEGATIVE':       dict(color='#e84848', guess='Vice Lens palette (negative red)'),
    'COLOR_PHONE_OS_BLUE':        dict(color='#4c9dff', guess='guess: the phone OS link blue (look.LINK); not in the Vice Lens palette'),
    '_COLOR_DEFAULT':        dict(color='#ff00ff', guess='unknown colour name: shown magenta so it stands out'),
}
POINT_SCALE = 0.85          # @PointSize -> units (PointSize 70 on TXT_Header ~= 60 units measured). guess-ish
LINE_HEIGHT = 1.30          # text line box / font size (fits the card height: 4 lines + meter + paddings = ~472 units)
CANVAS = (864, 1536)        # phone screen in units (see module doc)
METER_MARK = 0.123456789    # app2.METER_MARK: the payload rewrites this @Value; preview uses SAMPLE progress instead
SAMPLE = {                  # '@@JFM_<KEY>@@' slot -> preview text
    'TITLE': 'Jailbroken', 'ARTIST': 'Fax Gang', 'TEL': '0:04', 'TREM': '-3:40', 'PLAY': 'Pause',
    'STATUS': 'Track 448 of 2396  |  Volume 85', 'ELAPSED_S': '4', 'TOTAL_S': '224',
}
FONT_FILES = {  # (font, weight) -> fontconfig pattern; files are embedded in the HTML and used to measure text
    ('body', 400): 'Open Sans:regular', ('body', 600): 'Open Sans:semibold', ('body', 700): 'Open Sans:bold',
    ('condensed', 400): 'Open Sans:condensed', ('condensed', 700): 'Open Sans:condensed:bold',
}
CSS_STACK = {'body': "'Open Sans','Segoe UI',Arial,sans-serif", 'condensed': "'Open Sans Condensed','Arial Narrow',sans-serif"}

# ---------------------------------------------------------------------------------------------------------------------
# RBF tree -> El
# node forms (rbftree): ['S', name, hdr, children] | ['A', name, type, raw] | ['B', bytes]
# ---------------------------------------------------------------------------------------------------------------------
def s_kids(n, name=None): return [c for c in n[3] if c[0] == 'S' and (name is None or c[1] == name)]
def s_kid(n, name):
    k = s_kids(n, name); return k[0] if k else None
def s_text(n):
    if n is None: return None
    b = [c for c in n[3] if c[0] == 'B']
    return b[0][1].split(b'\0', 1)[0].decode('utf8', 'replace') if b else None
def attrs(n):
    out = {}
    for c in n[3]:
        if c[0] != 'A': continue
        t, raw = c[2], c[3]
        if t == 0x60: v = raw[2:].decode('latin1')
        elif t == 0x40: v = struct.unpack('<d', raw)[0]
        elif t == 0x10: v = struct.unpack('<q', raw)[0]
        elif t == 0x20: v = True
        elif t == 0x30: v = False
        elif t == 0x50: v = struct.unpack('<3d', raw)
        else: v = raw
        out[c[1]] = v
    return out
def strval(n, name): return s_text(s_kid(n, name))

CONTAINERS = {'UIScreen', 'rage__fwuiPanel', 'rage__fwuiStackPanel', 'rage__fwuiGrid', 'rage__fwuiScrollViewer', 'rage__fwuiViewbox'}

class El:
    def __init__(self, node, typ, parent=None):
        self.node, self.type, self.parent = node, typ, parent
        a = attrs(node)
        self.name = strval(node, 'Name') or ''
        lpn = s_kid(node, 'LayoutParams'); lp = attrs(lpn) if lpn else {}
        self.margin = [lp.get(k, 0.0) for k in ('leftMargin', 'topMargin', 'rightMargin', 'bottomMargin')]
        self.width, self.height = lp.get('width'), lp.get('height')   # set => fixed (app2 pairs them with CONTENT_MODE_RAW)
        self.wmode = strval(lpn, 'widthContentMode') if lpn else None
        self.hmode = strval(lpn, 'heightContentMode') if lpn else None
        self.ha = (strval(lpn, 'horizontalAlignment') if lpn else None) or 'HALIGN_STRETCH'
        self.va = (strval(lpn, 'verticalAlignment') if lpn else None) or 'VALIGN_STRETCH'
        self.para = strval(node, 'ParagraphStyle') or 'SINGLELINE'; self.trunc = strval(node, 'TruncationType'); self.autosize = strval(node, 'AutoSize'); self.talign = strval(node, 'HAlign')
        self.lp_raw = {k: v for k, v in lp.items()}
        spn = s_kid(node, 'SpecializedLayoutParams'); self.spec = attrs(spn) if spn else {}
        self.orient = (strval(spn, 'orientation') if spn else None) or 'PANEL_ORIENT_VERTICAL'
        self.tracks = {}
        if spn is not None:
            for key in ('rows', 'columns'):
                tn = s_kid(spn, key)
                if tn is not None:
                    self.tracks[key] = [dict(attrs(it), type=strval(it, 'type') or 'SIZING_TYPE_STAR') for it in s_kids(tn, 'Item')]
        dpn = s_kid(node, 'DependencyLayoutParams'); dep = attrs(dpn) if dpn else {}
        self.row, self.col = dep.get('row', 0), dep.get('column', 0)
        self.rowspan, self.colspan = max(1, dep.get('rowSpan', 1)), max(1, dep.get('columnSpan', 1))
        self.style = strval(node, 'Style')
        self.color = strval(node, 'Color')
        rp = s_kid(node, 'RadiusProperties'); self.radius = attrs(rp).get('RadiusX') if rp else None
        self.raw_text = strval(node, 'RawText')
        self.loc_text = strval(node, 'Text')
        self.point_size = a.get('PointSize')
        self.visible = a.get('Visible', True)
        self.alpha = a.get('Alpha')
        self.value, self.maximum = a.get('Value'), a.get('Maximum')
        self.meter_fill = self._fill(node, 'FillProperties'); self.meter_track = self._fill(node, 'TrackProperties')
        self.behaviors = []
        bs = s_kid(node, 'BehaviorSet')
        if bs is not None and s_kid(bs, 'Behaviors') is not None:
            for it in s_kids(s_kid(bs, 'Behaviors'), 'Item'):
                self.behaviors.append((attrs(it).get('type'), strval(it, 'Name'),
                                       s_text(s_kid(s_kid(it, 'ScriptEventOp'), 'HashParameter')) if s_kid(it, 'ScriptEventOp') else None))
        self.focusable = any(b[0] == 'uiScreenFocusableBehavior' for b in self.behaviors)
        self.event = next((b[2] for b in self.behaviors if b[2]), None)
        self.bindings = []      # (member, path, Converter node or None)
        bset = s_kid(node, 'BindingSet')
        if bset is not None and s_kid(bset, 'LinkRequests') is not None:
            for it in s_kids(s_kid(bset, 'LinkRequests'), 'Item'):
                mp, bsu = s_kid(it, 'MemberPath'), s_kid(it, 'BindingSetup')
                self.bindings.append((strval(mp, 'Path') if mp else None, strval(bsu, 'Path') if bsu else None,
                              s_kid(it, 'Converter')))
        ch = s_kid(node, 'Children')
        self.children = []
        if ch is not None:
            for it in s_kids(ch, 'Item'):
                t = attrs(it).get('type')
                if t: self.children.append(El(it, t, self))
        self.rect = (0, 0, 0, 0); self.desired = (0, 0)

    @staticmethod
    def _fill(node, key):
        p = s_kid(node, key)
        if p is None: return None
        fp = s_kid(p, 'FillParameters')
        if fp is None: return None
        return dict(color=strval(fp, 'Color'), alpha=attrs(fp).get('Alpha'))

    def walk(self):
        yield self
        for c in self.children: yield from c.walk()

def load_tree(args):
    if args.live:
        import importlib.util
        spec = importlib.util.spec_from_file_location('layout', os.path.join(args.app, 'layout.py'))
        mod = importlib.util.module_from_spec(spec); spec.loader.exec_module(mod)
        top, t = mod.app.app_screen(); src = 'live: %s/layout.py' % args.app
    else:
        path = args.rbf or os.path.join(args.app, 'build', 'rbf', 'screen.rbf')
        top, t = rbf_parse(open(path, 'rb').read()); src = path
        lay = os.path.join(args.app, 'layout.py')
        if not args.rbf and os.path.exists(lay) and os.path.getmtime(lay) > os.path.getmtime(path) + 1:
            print('warning: layout.py is newer than %s; run make or use --live' % src, file=sys.stderr)
    roots = [n for n in t if n[0] == 'S']
    root = roots[0]
    return El(root, root[1] if root[1] != 'Item' else attrs(root).get('type')), src

# ---------------------------------------------------------------------------------------------------------------------
# text: resolve style, substitute slots, measure with the same font file the HTML embeds
# ---------------------------------------------------------------------------------------------------------------------
_font_cache, _font_path = {}, {}
def font_file(font, weight):
    key = (font, weight)
    if key not in _font_path:
        pat = FONT_FILES.get(key) or FONT_FILES.get((font, 400))
        try:
            p = subprocess.run(['fc-match', '-f', '%{file}', pat], capture_output=True, text=True, timeout=5).stdout.strip()
        except Exception: p = ''
        _font_path[key] = p if p and os.path.exists(p) else None
    return _font_path[key]
def text_width(s, font, weight, size):
    p = font_file(font, weight)
    if p:
        try:
            from PIL import ImageFont
            if p not in _font_cache: _font_cache[p] = ImageFont.truetype(p, 200)
            return _font_cache[p].getlength(s) * size / 200.0
        except Exception: pass
    return len(s) * size * (0.46 if font == 'condensed' else 0.56)   # fallback heuristic

def look(name, fallback):
    return STYLE_MAP.get(name) or STYLE_MAP[fallback]
def color_of(name, default=None):
    if not name: return default
    return (STYLE_MAP.get(name) or STYLE_MAP['_COLOR_DEFAULT'])['color']
def text_look(e):
    st = dict(look(e.style, '_TEXT_DEFAULT'))
    if e.point_size: st['size'] = e.point_size * POINT_SCALE
    if e.color: st['color'] = color_of(e.color)
    return st
TEXTS = {}                  # 'Model.field' -> text a RawText binding shows (sample list rows: --rows)
INTS = {}                   # 'Model.field' -> int, for bindings shown as text (the list rows' values)
def bound_text(e):
    for m, p, conv in e.bindings:
        if m != 'RawText': continue
        if p in TEXTS: return TEXTS[p]
        if p in INTS:
            v, ct = INTS[p], attrs(conv).get('type') if conv is not None else None
            if ct == 'rage__fwuiTimeStringValueConversion': return '%d:%02d' % (v // 60000, v // 1000 % 60)
            mx = attrs(conv).get('MaxValue') if conv is not None else None
            return str(min(v, mx) if mx is not None else v)
    return None
def display_text(e):
    b = bound_text(e)
    if b is not None: s = b
    elif e.raw_text is not None:
        s = re.sub(r'@@JFM_(\w+)@@', lambda m: SAMPLE.get(m.group(1), m.group(0)), e.raw_text)
    elif e.loc_text is not None: s = '[' + e.loc_text + ']'
    else: s = ''
    return s.upper() if text_look(e).get('upper') else s

# ---------------------------------------------------------------------------------------------------------------------
# layout: WPF-like measure / arrange
# ---------------------------------------------------------------------------------------------------------------------
INF = float('inf')
class Layout:
    def __init__(self, focused, values=None):
        self.focused = focused
        self.values = values or {}      # 'Model.field' -> int (--int)

    def shown(self, e):
        """Rendered?  Visible=false collapses; a Visible binding to *.focusable.Focused shows only on the focused
        one; a Visible binding to an int seeded with --int shows while its comparison holds (unseeded: ignored)."""
        if e.visible is False:   # hidden until a binding says so: shown when a seeded int's comparison holds
            return any(m == 'Visible' and p in self.values for m, p, conv in e.bindings) and \
                all(bool_of(conv, self.values[p]) for m, p, conv in e.bindings if m == 'Visible' and p in self.values)
        for m, p, conv in e.bindings:
            if m != 'Visible': continue
            if p and p.endswith('focusable.Focused'):
                a = e.parent
                while a is not None and not a.focusable: a = a.parent
                return a is not None and a is self.focused
            if p in self.values and not bool_of(conv, self.values[p]): return False
        return True

    def alpha(self, e):
        """CSS opacity 0..1: an Alpha bound to an int seeded with --int (bind_alpha), else the element's own."""
        for m, p, conv in e.bindings:
            if m == 'Alpha' and p in self.values: return mapped(conv, self.values[p]) / 100.0
        return 1.0 if e.alpha is None else e.alpha / 100.0

    def takes_space(self, e):   # bound visibility (focus ring) keeps its slot; a hidden list row shown by a seeded int takes one
        if e.visible is False: return self.shown(e)
        if any(m == 'Visible' and p in self.values and p.startswith('PhoneRow') for m, p, c in e.bindings): return self.shown(e)
        return True

    def measure(self, e, aw, ah):
        if not self.takes_space(e): e.desired = (0, 0); return 0, 0
        ml, mt, mr, mb = e.margin
        iw = e.width if e.width is not None else max(0, aw - ml - mr)
        ih = e.height if e.height is not None else max(0, ah - mt - mb)
        cw, ch = self.measure_content(e, iw, ih)
        w = e.width if e.width is not None else cw
        h = e.height if e.height is not None else ch
        e.desired = (w, h)
        return w + ml + mr, h + mt + mb

    def measure_content(self, e, iw, ih):
        t = e.type
        if t == 'UIText':
            s = display_text(e); st = text_look(e)
            if not s.strip() and (e.width == 0 or e.height == 0): return 0, 0
            tw = text_width(s, st['font'], st.get('weight', 400), st['size'])
            if e.para == 'MULTILINE' and iw < tw:   # wrapped: the lines at the width it gets (greedy, by words)
                lines, cur = 1, 0.0; sp = text_width(' ', st['font'], st.get('weight', 400), st['size'])
                for wd in s.split(' '):
                    ww = text_width(wd, st['font'], st.get('weight', 400), st['size'])
                    if cur and cur + sp + ww > iw: lines += 1; cur = ww
                    else: cur += (sp if cur else 0) + ww
                return iw, lines * st['size'] * LINE_HEIGHT
            return tw, st['size'] * LINE_HEIGHT
        if t == 'rage__fwuiStackPanel':
            pad = e.spec.get('padding', 0.0); kids = [c for c in e.children if self.takes_space(c)]
            horiz = e.orient == 'PANEL_ORIENT_HORIZONTAL'
            sizes = [self.measure(c, INF, ih) if horiz else self.measure(c, iw, INF) for c in kids]
            if not sizes: return 0, 0
            if horiz: return sum(s[0] for s in sizes) + pad * (len(sizes) - 1), max(s[1] for s in sizes)
            return max(s[0] for s in sizes), sum(s[1] for s in sizes) + pad * (len(sizes) - 1)
        if t == 'rage__fwuiGrid':
            return self.grid(e, iw, ih, measure_only=True)
        if t == 'rage__fwuiScrollViewer':
            horiz = e.spec.get('scrollHorizontally', False); vert = e.spec.get('scrollVertically', True)
            sizes = [self.measure(c, INF if horiz else iw, INF if vert else ih) for c in e.children]
            return (max(s[0] for s in sizes), max(s[1] for s in sizes)) if sizes else (0, 0)
        if e.children:   # Panel, UIScreen, Viewbox, anything else with children: overlay
            sizes = [self.measure(c, iw, ih) for c in e.children]
            return max(s[0] for s in sizes), max(s[1] for s in sizes)
        return 0, 0      # rect, meter, image, icon...: no intrinsic size

    def arrange(self, e, x, y, w, h):
        ml, mt, mr, mb = e.margin
        sx, sy, sw, sh = x + ml, y + mt, max(0, w - ml - mr), max(0, h - mt - mb)
        dw, dh = e.desired
        if e.width is not None: ew = e.width
        elif e.ha == 'HALIGN_STRETCH': ew = sw
        else: ew = dw
        if e.height is not None: eh = e.height
        elif e.va == 'VALIGN_STRETCH': eh = sh
        else: eh = dh
        ex = sx if e.ha == 'HALIGN_LEFT' else sx + sw - ew if e.ha == 'HALIGN_RIGHT' else sx + (sw - ew) / 2
        ey = sy if e.va == 'VALIGN_TOP' else sy + sh - eh if e.va == 'VALIGN_BOTTOM' else sy + (sh - eh) / 2
        e.rect = (ex, ey, ew, eh)
        self.arrange_content(e)

    def arrange_content(self, e):
        x, y, w, h = e.rect; t = e.type
        if t == 'rage__fwuiStackPanel':
            pad = e.spec.get('padding', 0.0); horiz = e.orient == 'PANEL_ORIENT_HORIZONTAL'
            # content is laid out from the start; extra room is left at the end (stack's own alignment centres it)
            for c in e.children:
                if not self.takes_space(c): c.rect = (x, y, 0, 0); continue
                ml, mt, mr, mb = c.margin; cw, ch = c.desired[0] + ml + mr, c.desired[1] + mt + mb
                if horiz: self.arrange(c, x, y, cw, h); x += cw + pad
                else: self.arrange(c, x, y, w, ch); y += ch + pad
        elif t == 'rage__fwuiGrid':
            self.grid(e, w, h, measure_only=False)
        elif t == 'rage__fwuiScrollViewer':
            for c in e.children:
                ml, mt, mr, mb = c.margin
                self.arrange(c, x, y, w, max(h, c.desired[1] + mt + mb))
        else:
            for c in e.children: self.arrange(c, x, y, w, h)

    def grid(self, e, w, h, measure_only):
        rows = e.tracks.get('rows') or [dict(type='SIZING_TYPE_STAR')]
        cols = e.tracks.get('columns') or [dict(type='SIZING_TYPE_STAR')]
        kids = [c for c in e.children if self.takes_space(c)]
        def cell(c): return (min(c.row, len(rows) - 1), min(c.col, len(cols) - 1))
        # measure children against fixed tracks where known, otherwise unbounded
        def fixed(tr, i): return tr[i]['size'] if tr[i]['type'] == 'SIZING_TYPE_PIXEL' else None
        need_r, need_c = [0.0] * len(rows), [0.0] * len(cols)
        for c in kids:
            r, k = cell(c)
            fw = sum(fixed(cols, j) or 0 for j in range(k, min(k + c.colspan, len(cols)))) if all(fixed(cols, j) is not None for j in range(k, min(k + c.colspan, len(cols)))) else (w if w < INF else INF)
            fh = sum(fixed(rows, j) or 0 for j in range(r, min(r + c.rowspan, len(rows)))) if all(fixed(rows, j) is not None for j in range(r, min(r + c.rowspan, len(rows)))) else (h if h < INF else INF)
            if measure_only: cw, ch = self.measure(c, fw, fh)
            else: ml, mt, mr, mb = c.margin; cw, ch = c.desired[0] + ml + mr, c.desired[1] + mt + mb
            if c.colspan == 1: need_c[k] = max(need_c[k], cw)
            if c.rowspan == 1: need_r[r] = max(need_r[r], ch)
        def sizes(tr, need, total):
            out = []
            for i, d in enumerate(tr):
                if d['type'] == 'SIZING_TYPE_PIXEL': v = d.get('size', 0.0)
                elif d['type'] == 'SIZING_TYPE_AUTO': v = need[i]
                else: v = None
                if v is not None: v = max(v, d.get('minSize', 0.0)); v = min(v, d.get('maxSize', INF))
                out.append(v)
            stars = [i for i, v in enumerate(out) if v is None]
            if stars:
                weight = {i: tr[i].get('size', 1.0) or 1.0 for i in stars}
                if total < INF:
                    left = max(0.0, total - sum(v for v in out if v is not None)); tw = sum(weight.values())
                    for i in stars: out[i] = max(tr[i].get('minSize', 0.0), left * weight[i] / tw)
                else:   # content-sized grid: a star track is as big as its content
                    for i in stars: out[i] = max(need[i], tr[i].get('minSize', 0.0))
            return out
        rs, cs = sizes(rows, need_r, h), sizes(cols, need_c, w)
        if measure_only: return sum(cs), sum(rs)
        x0, y0 = e.rect[0], e.rect[1]
        for c in e.children:
            if not self.takes_space(c): c.rect = (x0, y0, 0, 0); continue
            r, k = cell(c)
            cx = x0 + sum(cs[:k]); cy = y0 + sum(rs[:r])
            self.arrange(c, cx, cy, sum(cs[k:k + c.colspan]), sum(rs[r:r + c.rowspan]))

# ---------------------------------------------------------------------------------------------------------------------
# HTML
# ---------------------------------------------------------------------------------------------------------------------
TYPE_HUE = {'UIScreen': 0, 'rage__fwuiGrid': 30, 'rage__fwuiScrollViewer': 60, 'rage__fwuiStackPanel': 120,
            'rage__fwuiPanel': 200, 'UIRectangle': 260, 'UIText': 300, 'UIMeter': 330}
def short_type(t): return t.replace('rage__fwui', '').replace('rage__', '')
def rgba(hexc, a):
    hexc = hexc.lstrip('#'); r, g, b = (int(hexc[i:i + 2], 16) for i in (0, 2, 4))
    return 'rgba(%d,%d,%d,%.3f)' % (r, g, b, a)
def fmt(v): return ('%.2f' % v).rstrip('0').rstrip('.')

def bool_of(conv, v):
    """bind_if: does the int v satisfy (v OP conv's target)?"""
    if conv is None: return True
    tv = s_kid(conv, 'TargetValue')
    target = int(attrs(tv).get('value', 0)) if tv is not None else 0
    op = strval(conv, 'Operator') or 'EQUAL'
    return {'EQUAL': v == target, 'NOT_EQUAL': v != target, 'GREATER': v > target, 'LESS': v < target,
            'GREATER_EQUAL': v >= target, 'LESS_EQUAL': v <= target}.get(op, v == target)

def mapped(conv, v):
    """bind_alpha / bind_map: the value for v from the converter's dictionary, else its Default."""
    if conv is None: return 100
    table = {}
    d = s_kid(conv, 'Dictionary')
    if d is not None:
        for it in s_kids(d, 'Item'):
            a = attrs(it)
            if 'key' in a and 'value' in a: table[int(a['key'])] = int(a['value'])
    if v not in table: return int(attrs(conv).get('Default', 100))
    return table[v]

def tex_of(conv, v):
    """An int -> texture name dictionary converter (ui.icon_map): the texture for v."""
    d = s_kid(conv, 'Dictionary') if conv is not None else None
    for it in (s_kids(d, 'Item') if d is not None else []):
        if str(attrs(it).get('key')) == str(v): return s_text(it)
    return None
def sample_rows(root, n):
    """--rows: seed a ui.list_view's row models (PhoneRow<i>, PhoneList) with n sample rows."""
    paths = {p for e in root.walk() for m, p, c in e.bindings if p}
    if not any(p.startswith('PhoneRow') for p in paths): return {}
    icons = max((len(s_kids(s_kid(c, 'Dictionary'), 'Item')) for e in root.walk() for m, p, c in e.bindings
                 if m == 'TiledTextureId' and p and p.startswith('PhoneRow') and c is not None and s_kid(c, 'Dictionary') is not None), default=0)
    names = ['Apples', 'Bananas', 'Cherries', 'Dates', 'Figs', 'Grapes', 'Kiwis', 'Lemons']
    vals = {'PhoneList._widgetSubheaderText': n, 'PhoneList._widgetHeaderText': 63}
    for i in range(32):
        vals['PhoneRow%d._widgetHeaderText' % i] = (1 + (1 + i % icons if icons else 0)) if i < n else 0
        vals['PhoneRow%d._widgetSubheaderText' % i] = (i * 7) % 23 if i < n else 0
        TEXTS['PhoneRow%d._widgetHeaderRawText' % i] = '%s %d' % (names[i % 8], i + 1)
        TEXTS['PhoneRow%d._widgetSubheaderRawText' % i] = 'Row %d of %d' % (i + 1, n)
    INTS.update({k: v for k, v in vals.items() if k.endswith('_widgetSubheaderText') and k.startswith('PhoneRow')})
    return vals

def emit(e, L, debug, parent_xy, out, used_fonts, depth=0):
    if not L.shown(e): return
    x, y, w, h = e.rect; px, py = parent_xy
    cls = ['el', 't-' + short_type(e.type)]
    style = ['left:%spx' % fmt(x - px), 'top:%spx' % fmt(y - py), 'width:%spx' % fmt(w), 'height:%spx' % fmt(h)]
    op = L.alpha(e)
    if op < 1.0: style.append('opacity:%s' % fmt(op))
    inner = ''
    if e.type == 'UIRectangle':
        st = look(e.style, '_RECT_DEFAULT') if e.style else {}
        col = color_of(e.color) if e.color else st.get('color', STYLE_MAP['_RECT_DEFAULT']['color'])
        rad = e.radius if e.radius is not None else st.get('radius', 0)
        style += ['background:%s' % col, 'border-radius:%spx' % fmt(min(rad, w / 2, h / 2))]
    elif e.type == 'UIText':
        st = text_look(e); used_fonts.add((st['font'], st.get('weight', 400)))
        align = {'HALIGN_RIGHT': 'right', 'HALIGN_CENTER': 'center'}.get(e.ha, 'left')
        if e.talign: align = {'RIGHT': 'right', 'CENTER': 'center'}.get(e.talign, 'left')
        style += ["font-family:%s" % ('jfm-' + st['font'] + "," + CSS_STACK[st['font']]), 'font-weight:%d' % st.get('weight', 400),
                  'font-size:%spx' % fmt(st['size']), 'line-height:%spx' % fmt(st['size'] * LINE_HEIGHT),
                  'color:%s' % st['color'], 'text-align:%s' % align]
        if e.para == 'MULTILINE': style.append('white-space:normal')
        if e.trunc == 'ELLIPSIS': style += ['overflow:hidden', 'text-overflow:ellipsis']
        if e.autosize == 'SHRINK_TO_FIT_TEXTFIELD':
            tw = text_width(display_text(e), st['font'], st.get('weight', 400), st['size'])
            if tw > w > 0: style.append('font-size:%spx' % fmt(st['size'] * w / tw))
        inner = html.escape(display_text(e))
    elif e.type == 'UIMeter':
        if e.value is not None and abs(e.value - METER_MARK) < 1e-6:
            frac = float(SAMPLE['ELAPSED_S']) / max(1.0, float(SAMPLE['TOTAL_S']))
        else:
            val = next((L.values[p] for m, p, c in e.bindings if m == 'Value' and p in L.values), e.value)
            mx = e.maximum or (100.0 if (val or 0) > 1 else 1.0); frac = (val or 0) / mx
        frac = max(0.0, min(1.0, frac))
        tr, fl = e.meter_track or {}, e.meter_fill or {}
        tcol = color_of(tr.get('color'), '#333'); ta = tr.get('alpha'); ta = 1.0 if ta is None else ta / 100.0   # Alpha read as percent (guess)
        fcol = color_of(fl.get('color'), '#fff')
        rad = min(h / 2, 6)
        inner = ('<div class="mt" style="background:%s;border-radius:%spx"></div>'
                 '<div class="mf" style="width:%s%%;background:%s;border-radius:%spx"></div>') % (rgba(tcol, ta), fmt(rad), fmt(frac * 100), fcol, fmt(rad))
    elif e.type in ('UIImage', 'UIIcon', 'UICircle'):
        tex = next((tex_of(c, L.values[p]) for m, p, c in e.bindings if m == 'TiledTextureId' and p in L.values), None)
        cls.append('ph'); inner = '<span>%s</span>' % html.escape(tex or e.name)
    if e.type == 'rage__fwuiScrollViewer': style.append('overflow:hidden')
    if e.focusable and e is L.focused: cls.append('focused')
    tip = '%s %s\nrect x=%s y=%s w=%s h=%s\nLP %s ha=%s va=%s%s%s%s' % (
        short_type(e.type), e.name, fmt(x), fmt(y), fmt(w), fmt(h),
        ' '.join('%s=%s' % (k, fmt(v) if isinstance(v, float) else v) for k, v in e.lp_raw.items()) or '-',
        e.ha[7:], e.va[7:], ('\nstyle ' + e.style) if e.style else '', ('\nevent ' + e.event) if e.event else '',
        ''.join('\nbind %s <- %s' % b[:2] for b in e.bindings))
    attrs_ = ' data-name="%s" data-type="%s"' % (html.escape(e.name), short_type(e.type))
    if debug:
        attrs_ += ' title="%s"' % html.escape(tip)
        style.append('outline:1px dashed hsla(%d,90%%,45%%,.9)' % TYPE_HUE.get(e.type, 90))
    out.append('%s<div class="%s"%s style="%s">%s' % ('  ' * depth, ' '.join(cls), attrs_, ';'.join(style), inner))
    if debug and e.name:
        pos = 'bottom:0' if e.type == 'UIRectangle' else 'top:0'   # rects label bottom-left so they don't cover their siblings
        out.append('<b class="dbg" style="%s;color:hsl(%d,90%%,32%%)">%s</b>' % (pos, TYPE_HUE.get(e.type, 90), html.escape(e.name)))
    for c in e.children: emit(c, L, debug, (x, y), out, used_fonts, depth + 1)
    out.append('</div>')

def font_faces(used):
    css = []
    for font, weight in sorted(used):
        p = font_file(font, weight)
        if not p: continue
        fmt_ = 'opentype' if p.endswith('.otf') else 'truetype'
        data = base64.b64encode(open(p, 'rb').read()).decode()
        css.append("@font-face{font-family:'jfm-%s';font-weight:%d;src:url(data:font/%s;base64,%s) format('%s')}"
                   % (font, weight, 'otf' if fmt_ == 'opentype' else 'ttf', data, fmt_))
    return '\n'.join(css)

def write_html(root, L, args, src, path):
    W, H = CANVAS; s = args.scale; bez = 44
    body, used = [], set()
    emit(root, L, args.debug, (0, 0), body, used)
    fw, fh = (W + 2 * bez) * s, (H + 2 * bez + 120) * s
    page = """<!doctype html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Jellyfin FM preview</title>
<style>
%(fonts)s
:root{color-scheme:dark}
body{margin:0;background:#16181c;color:#aab;font:13px/1.4 system-ui,sans-serif;display:flex;flex-direction:column;align-items:center;padding:16px}
#wrap{width:%(fw)spx;height:%(fh)spx;position:relative}
#phone{position:absolute;left:0;top:0;transform:scale(%(s)s);transform-origin:0 0;width:%(pw)spx;height:%(ph)spx;
  background:linear-gradient(160deg,#f2f2f4,#cfd0d4);border-radius:120px;box-shadow:0 0 0 6px #9a9ba0 inset,0 20px 60px rgba(0,0,0,.6)}
#phone .spk{position:absolute;left:50%%;top:26px;width:140px;height:14px;margin-left:-70px;border-radius:7px;background:#2a2a2e}
#phone .btm{position:absolute;left:50%%;bottom:26px;width:90px;height:18px;margin-left:-45px;border-radius:9px;background:#2a2a2e}
#screen{position:absolute;left:%(bez)spx;top:%(top)spx;width:%(W)spx;height:%(H)spx;overflow:hidden;border-radius:32px;background:#111}
.el{position:absolute;box-sizing:border-box;white-space:pre;overflow:visible}
.t-UIText{text-rendering:geometricPrecision}
.mt,.mf{position:absolute;left:0;top:0;height:100%%}
.mt{width:100%%}
.ph{background:repeating-linear-gradient(45deg,rgba(255,255,255,.25) 0 6px,rgba(0,0,0,.15) 6px 12px);font-size:20px;color:#000}
.dbg{position:absolute;left:1px;font:600 15px/1 monospace;background:rgba(255,255,255,.8);padding:1px 2px;white-space:nowrap;pointer-events:none;z-index:10}
#info{margin-top:8px;max-width:%(fw)spx;text-align:center}
</style></head><body>
<div id="wrap"><div id="phone"><div class="spk"></div><div id="screen">
%(body)s
</div><div class="btm"></div></div></div>
<div id="info">source %(src)s &middot; canvas %(W)sx%(H)s units &middot; focus %(focus)s &middot; generated %(when)s%(dbg)s</div>
</body></html>
""" % dict(fonts=font_faces(used), fw=fmt(fw), fh=fmt(fh), s=s, pw=W + 2 * bez, ph=H + 2 * bez + 120, bez=bez,
           top=bez + 60, W=W, H=H, body='\n'.join(body), src=html.escape(src),
           focus=html.escape(L.focused.name if L.focused else 'none'), when=time.strftime('%Y-%m-%d %H:%M:%S'),
           dbg=' &middot; debug: hover an element for its rect / LayoutParams' if args.debug else '')
    os.makedirs(os.path.dirname(path), exist_ok=True)
    open(path, 'w').write(page)
    return fw, fh

# ---------------------------------------------------------------------------------------------------------------------
# PNG (optional): playwright, else chromium --screenshot; profiles/temp files go under $TMPDIR, never /tmp
# ---------------------------------------------------------------------------------------------------------------------
def tmp_root():
    d = os.environ.get('TMPDIR') or os.path.join(HERE, 'scratch')
    if os.path.realpath(d).startswith('/tmp'): d = os.path.join(HERE, 'scratch')
    os.makedirs(d, exist_ok=True); return d
def find_chromium():
    for c in ('chromium', 'chromium-browser', 'google-chrome-stable', 'google-chrome'):
        for d in os.environ.get('PATH', '').split(':'):
            p = os.path.join(d, c)
            if os.path.isfile(p) and os.access(p, os.X_OK): return p
    return None
def save_png(html_path, png_path, size):
    w, h = int(math.ceil(size[0])) + 32, int(math.ceil(size[1])) + 60
    env_tmp = tmp_root(); os.environ['TMPDIR'] = env_tmp
    url = 'file://' + os.path.abspath(html_path)
    try:
        from playwright.sync_api import sync_playwright
        with sync_playwright() as p:
            try: b = p.chromium.launch()
            except Exception:
                exe = find_chromium()
                if not exe: raise
                b = p.chromium.launch(executable_path=exe)
            pg = b.new_page(viewport={'width': w, 'height': h}, device_scale_factor=2)
            pg.route('**/*', lambda r: r.continue_() if r.request.url.startswith('file:') or r.request.url.startswith('data:') else r.abort())
            pg.goto(url); pg.wait_for_timeout(150)
            pg.locator('#wrap').screenshot(path=png_path); b.close()
        return 'playwright'
    except Exception as ex:
        print('playwright screenshot failed (%s); trying the chromium CLI' % str(ex).splitlines()[0][:120], file=sys.stderr)
    exe = find_chromium()
    if not exe: return None
    import tempfile
    prof = tempfile.mkdtemp(prefix='jfm-preview-', dir=env_tmp)
    r = subprocess.run([exe, '--headless=new', '--no-first-run', '--disable-gpu', '--disable-background-networking',
                        '--disable-component-update', '--user-data-dir=' + prof, '--hide-scrollbars',
                        '--window-size=%d,%d' % (w, h), '--screenshot=' + os.path.abspath(png_path), url],
                       capture_output=True, text=True, timeout=60, env=dict(os.environ, TMPDIR=env_tmp))
    import shutil; shutil.rmtree(prof, ignore_errors=True)
    return 'chromium cli' if r.returncode == 0 and os.path.exists(png_path) else None

# ---------------------------------------------------------------------------------------------------------------------
def print_tree(e, L, depth=0):
    x, y, w, h = e.rect
    flag = '' if L.shown(e) else '  (hidden)'
    txt = ('  "%s"' % display_text(e)) if e.type == 'UIText' else ''
    print('%s%-22s %-18s x=%5.0f y=%5.0f w=%5.0f h=%5.0f%s%s' % ('  ' * depth, short_type(e.type), e.name, x, y, w, h, txt, flag))
    for c in e.children: print_tree(c, L, depth + 1)

def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--debug', action='store_true', help='outline every element with its name; hover for details')
    ap.add_argument('app', nargs='?', default='.', help='app directory (default: the current one)')
    ap.add_argument('--live', action='store_true', help='build the screen from layout.py in memory (needs the game extract)')
    ap.add_argument('--rbf', help='render another RBF screen file instead of <app>/build/rbf/screen.rbf')
    ap.add_argument('--focus', default=None, help='name of the focused button (default: first focusable), or "none"')
    ap.add_argument('--sample', action='append', default=[], metavar='KEY=VALUE', help='override slot sample text')
    ap.add_argument('--int', action='append', default=[], metavar='PATH=N',
                    help='seed an int for its Visible / Alpha bindings, e.g. --int PhoneApp._widgetHeaderText=11 '
                         '(repeatable; bindings to unseeded ints are ignored)')
    ap.add_argument('--rows', type=int, default=6, help='sample rows in a ui.list_view (default 6, 0: empty)')
    ap.add_argument('--out', default=None, help='default: <app>/build/preview/app.html')
    ap.add_argument('--scale', type=float, default=0.5, help='display scale of the phone in the HTML (default 0.5)')
    ap.add_argument('--no-png', action='store_true')
    ap.add_argument('--tree', action='store_true', help='print the laid-out element tree')
    args = ap.parse_args()
    args.app = os.path.abspath(args.app)
    if not args.out: args.out = os.path.join(args.app, 'build', 'preview', 'app.html')
    for kv in args.sample:
        k, _, v = kv.partition('='); SAMPLE[k.upper()] = v
    values = {}
    for kv in args.int:
        k, _, v = kv.partition('=')
        try: values[k.strip()] = int(v)
        except ValueError: sys.exit('--int %s: %r is not an int' % (kv, v))
    if 'PhoneNav._widgetHeaderText' in values: values.setdefault('PhoneExt._widgetHeaderText', values['PhoneNav._widgetHeaderText'])   # (ui.PAGE2: the page again)

    root, src = load_tree(args)
    for k, v in sample_rows(root, max(0, min(32, args.rows))).items(): values.setdefault(k, v)
    focusables = [e for e in root.walk() if e.focusable]
    if args.focus == 'none': focused = None
    elif args.focus:
        focused = next((e for e in focusables if e.name == args.focus), None)
        if focused is None: sys.exit('no focusable named %s; have: %s' % (args.focus, ', '.join(e.name for e in focusables)))
    else: focused = focusables[0] if focusables else None
    L = Layout(focused, values)
    W, H = CANVAS
    L.measure(root, W, H); L.arrange(root, 0, 0, W, H)
    if args.tree: print_tree(root, L)
    size = write_html(root, L, args, src, args.out)
    print('wrote %s' % os.path.relpath(args.out, os.getcwd()))
    if not args.no_png:
        png = os.path.splitext(args.out)[0] + '.png'
        how = save_png(args.out, png, size)
        print('wrote %s (%s)' % (os.path.relpath(png, os.getcwd()), how) if how else
              'PNG skipped: no headless browser (playwright / chromium) available')

if __name__ == '__main__':
    main()
