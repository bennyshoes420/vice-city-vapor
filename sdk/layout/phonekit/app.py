"""App: one custom phone app = its screen (an edited copy of the game's unused dev-app screen, app_sandbox_main) +
the C header its payload is built with. The framework (framework.py, built into the host phoned) provides the launcher
state, the home-grid entry, the name label and the icon; the host swaps the app's screen in while its entry has focus."""
import copy, json, os, struct, sys, zlib
from .rbftree import parse, serialize, S, AI, AB
from . import ui
from .ui import CHILDREN
from .game import (game_nodes, load, original, kid, kids, text, attr, set_text, find, named, beh, drop, insert_before, replace_op, raw_text,
                   flowop, joaat, F_SANDBOX)
from .framework import GLYPHS, MODELS
from . import picture
import re
with open(os.path.join(os.path.dirname(__file__), '../../runtime/proto.h')) as f:
    proto = f.read()
FB_VERSION = re.search(r'#define FB_VERSION\s+"([^"]+)"', proto).group(1)
FB_SDK_VERSION = re.search(r'#define FB_SDK_VERSION\s+"([^"]+)"', proto).group(1)

BACK_ENABLED = True   # Circle: per-page behaviors (page 0: exit; others: their parent)
MAX_BINDINGS = 32
MAX_EVENTS = 0x60    # proto.h PH_MAXEV_ALL (past 32: FruitBasket 0.2)
EXT_VERSION = '0.2.0'   # the host with PH_CAP_EXT
ROWS_VERSION = '0.2.9'  # the host with PH_CAP_ROWS (ui.list_view)
TAKE_FLAG_ON_COLUMNS = True
FOCUS_NONE = 63      # setFocus's index on the host's FPAGE_NONE (past the children: no focus to take)
def _binding_limit(t, what='the screen', warn=False):
    """The game gathers a changed value's bindings into a 32-entry list on the stack without a bound check: a value
    with more than 32 bindings in a screen overwrote the stack (a crash ~5 s after the value changed)."""
    import collections
    c = collections.Counter()
    for it in find(t, lambda n: n[1] == 'BindingSetup'):
        p = [text(x) for x in it[3] if x[0] == 'S' and x[1] == 'Path']
        if p and '.' in p[0] and not p[0].startswith('^'): c[p[0]] += 1
    bad = [(k, v) for k, v in c.items() if v > MAX_BINDINGS]
    if bad:
        m = '%s: more than %d bindings to one value (the game overflows when it changes): %s' % (what, MAX_BINDINGS, ', '.join('%s %d' % kv for kv in bad))
        if not warn: sys.exit(m)
        print('WARNING ' + m)
    return c
def _spread_page(t):
    """The page value is what fills up (a Visible per page, tab highlights, Back behaviors...): its bindings past 32 move
    to ui.PAGE2(), the host's copy of the page (FruitBasket 0.2), written in the same frame."""
    ps = [x for it in find(t, lambda n: n[1] == 'BindingSetup') for x in it[3] if x[0] == 'S' and x[1] == 'Path' and text(x) == ui.PAGE()]
    for x in ps[MAX_BINDINGS:]: set_text(x, ui.PAGE2())
    if len(ps) > MAX_BINDINGS: ui.EXT.add('%d page bindings' % len(ps))
def _unique_focusables(t, page):
    """Focusable elements of a page need distinct names: the game resolves focus targets, focus restore and the
    highlight's focus binding by name (same-named rows: Down stuck on the first one, highlights wrong)."""
    seen = {}
    def own_focusable(n):
        def walk(x):
            if x[0] != 'S' or x[1] == 'Children': return False
            if x[1] == 'Item' and attr(x, 'type') == 'uiScreenFocusableBehavior': return True
            return any(walk(c) for c in x[3])
        return any(walk(c) for c in n[3] if c[0] == 'S' and c[1] != 'Children')
    def walk(n):
        if n[0] != 'S': return
        nm = next((c for c in n[3] if c[0] == 'S' and c[1] == 'Name'), None) if n[1] == 'Item' else None
        if nm is not None and own_focusable(n): seen[text(nm)] = seen.get(text(nm), 0) + 1
        for c in n[3]: walk(c)
    for n in t: walk(n)
    dup = sorted(k for k, v in seen.items() if v > 1)
    if dup: sys.exit('page %d: focusable elements share a name (give each its own): %s' % (page, ', '.join(dup)))

def _audit():
    sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools'))
    import audit; return audit

def base_screen():
    """The app screen's skeleton (our own, in the shape the phone's app host expects: the dev-app screen's names and
    Screen ID, which the launcher's flow and the host's swap use): a grid of a header row and a content row with the
    background, the header bar and title, and a scroll viewer around the content's stack panel."""
    from .ui import ITEM, V, LP, FILL, CENTER, AD as _AD
    def grid_child(**k): return ui._typed('DependencyLayoutParams', 'rage__GridChildParams', *[AI(n, v) for n, v in k.items()])
    def rnd(): return S('RadiusProperties', ui.AD('RadiusX', 32.0), ui.AD('RadiusY', 32.0))
    scr = S('UIScreen', FILL(),
            S('BehaviorSet', S('Behaviors', ITEM('uiScreenHotkeyBehavior', V('Name', 'back'),
                                                 S('ScriptEventOp', V('EventChannel', 'CELLPHONE'), V('HashParameter', 'EXIT')),
                                                 V('HintText', 'IB_BACK'), V('Message', 'rage__fwuiInputMessageBack')))),
            V('Name', 'SCRN_App_Sandbox_Main'),
            S('Children', ITEM('rage__fwuiGrid', FILL(),
                ui._typed('SpecializedLayoutParams', 'rage__GridParams',
                          S('rows', S('Item', ui.AD('size', 160.0)), S('Item', ui.AD('size', 1120.0)))),
                V('Name', 'GRD_Content'),
                S('Children',
                  ITEM('UIRectangle', FILL(), grid_child(rowSpan=2), V('Name', 'RECT_Background'), V('Color', 'COLOR_GRAY_LIGHT'), rnd()),
                  ITEM('UIRectangle', FILL(), V('Name', 'RECT_Header'), V('Color', 'COLOR_PURPLE'), rnd()),
                  ITEM('UIText', CENTER(), V('Style', 'MENU_HEADER'), V('Name', 'TXT_Header'), V('Color', 'COLOR_WHITE'), AI('PointSize', 70)),
                  ITEM('rage__fwuiScrollViewer', LP(va='VALIGN_STRETCH', m=(0, 16, 0, 0)),
                       S('BehaviorSet', S('Behaviors', ITEM('uiScreenNavigationBehavior', V('Name', 'navigable'),
                                                            S('NavData', V('Flags', 'NAV_FLAGS_WRAPPING_X NAV_FLAGS_WRAPPING_Y'))))),
                       ui._typed('SpecializedLayoutParams', 'rage__ScrollViewerParams', AB('scrollHorizontally', False)),
                       grid_child(row=1), V('Name', 'SV_Options'),
                       S('Children', ITEM('rage__fwuiStackPanel', LP(),
                           S('BehaviorSet', S('Behaviors', ITEM('rage__fwuiDisplayObjectBehavior', V('SymbolName', 'flash.display.Sprite')))),
                           ui._typed('SpecializedLayoutParams', 'rage__StackPanelParams', ui.AD('padding', 16.0)),
                           V('Name', 'SP_Options'))))))),
            V('InputContextType', 'PHONE'),
            S('Screen', V('ID', 'phone_app_sandbox_main')))
    return 1, [scr]

CREDITS_H = 64        # the credits strip (one line; each more line adds CREDIT_LINE_H)
CREDIT_LINE_H = 46
def text_w(t, size):
    """Width of t in game units at point size `size`, a little generous (the game's font, measured on its grid labels:
    ~0.56 em a lowercase letter, ~0.68 em a capital or digit, ~0.3 em a space or dot)."""
    em = 0.0
    for ch in t: em += 0.3 if ch in ' .,:;!|il\'' else 0.68 if (ch.isupper() or ch.isdigit() or ch in '@_mwMW') else 0.56
    return em * size * 1.08
ICON_DIR = os.path.join(os.path.dirname(os.path.abspath(__file__)), '../../../icons')   # (your own artwork: git-ignored)
LOGO_DIR = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'logos')             # (the SDK's: logos/README.md)
def logo_kind(label):
    """The logo for a link's label ('X', 'Instagram', 'YouTube', 'Ko-fi', 'GitHub'), or None (picture.SHARED)."""
    k = re.sub(r'[^a-z]', '', label.lower()); return k if k in picture.SHARED else None
def credit_logo(kind):
    """A credits logo as a white mask: icons/<kind>.png if you have one, else the SDK's (logos/), else a drawn stand-in
    (x, github) or None."""
    from PIL import Image, ImageDraw
    f = next((f for f in (os.path.join(d, kind + '.png') for d in (ICON_DIR, LOGO_DIR)) if os.path.exists(f)), os.path.join(LOGO_DIR, kind + '.png'))
    if os.path.exists(f):
        im = Image.open(f).convert('RGBA'); a = im.getchannel('A'); w = Image.new('RGBA', im.size, (255, 255, 255, 0)); w.putalpha(a); return w
    if kind not in ('x', 'github'):     # (said, so a build without them isn't shipped by mistake)
        import sys; print('phonekit: no %s - the %s logo is left out' % (os.path.relpath(f), kind), file=sys.stderr); return None
    S = 512; im = Image.new('RGBA', (S, S), (0, 0, 0, 0)); d = ImageDraw.Draw(im); W = (255, 255, 255, 255)
    if kind == 'x':          # two crossed strokes, one heavy, one light
        d.polygon([(70, 60), (190, 60), (442, 452), (322, 452)], fill=W)
        d.line([(430, 60), (82, 452)], fill=W, width=34)
    else:                    # github: a cat head in a disc
        d.ellipse((24, 24, 488, 488), fill=W); C = (0, 0, 0, 0)
        d.ellipse((140, 170, 372, 380), fill=C); d.polygon([(146, 250), (150, 120), (230, 180)], fill=C); d.polygon([(366, 250), (362, 120), (282, 180)], fill=C)
        d.rectangle((214, 370, 298, 470), fill=C)
    return im

def needs_text(reqs):
    """The Needs screen's list (client.c needs_text builds the same from APP_REQS)."""
    return '~n~~n~'.join('%s~n~~COLOR_GRAY_MID~%s~s~' % (a, b) for a, b in reqs)

class App:
    def __init__(self, name, slug, glyph, card=False, card_art=None, card_controls=False, header_color='COLOR_THEME_ACCENT_PRIMARY',
                 background='COLOR_BACKGROUND_XDARK', icon=None, icon_corner=0.5, title=None, header_style=None, header_bg=None, header_text_color=None, header_items=None, footer_items=None, footer_height=0, about=None, about_label='About',
                 version='0.1', requires=(), description='', depiction='', changes='', credits=(), credits_color='COLOR_TEXT_LIGHT_EMPHASIS_MEDIUM', credits_bg=None, tab_hotkey=False, depends=(), bar_items=None, bar_height=0, parents=None, single=True, no_credits=(), header=True, keep_circle=(), author='', game=None):
        """name: shown under the grid entry and in the header (up to 47 bytes); slug: short id ([a-z0-9_], up to 23
        chars: payload name, /data/fruitbasket/apps/<slug>); glyph: the icon, one of framework.GLYPHS (texture names);
        card: show the home-screen card for this app (one app at a time has it: the first that asks). It shows the app's
        text 0 / text 1 and int 0 of int 1 as a progress bar; card_art: a GLYPHS texture as its picture (else the glyph);
        card_controls: the card also has |< play/pause >| buttons (play/pause shows bit 0 of int 2 as playing; they call
        app_event(PHONE_EV_CARD_PREV / _PLAYPAUSE / _NEXT)); version: the app's version (app.json, the log);
        description: one line for stores (the lists show 95 characters); depiction: what the app is, for its page in a
        store (a few lines, '\n' between them; FruitBasket-repo uses the README's opening or "## Description" over it,
        so it's only needed without a README); changes: what's new in this
        version (stores that pick the app up from a GitHub release show the release's notes instead); author: who made
        it (stores show it); game: the game build the app reads and writes, e.g. '01.002.001': on any other build
        the app shows its Needs screen and phone_game_write() refuses (phone_game_supported());
        requires: [(what, where)], e.g. [('Jellyfin FM radio', 'github.com/user/repo')]: while app.c reports one of
        them missing (phone_require(i, 0)), the app shows a "Needs" screen listing them instead of its own;
        credits: a slim line pinned above the footer on every page: texts and (logo, text) pairs, logo one of
        picture.SHARED ('x', 'github'), e.g. ['Made by', ('x', '@me'), ('github', 'me')]; credits_color: its color;
        credits_bg: a color behind it (None: the page's own); no_credits: pages without it (e.g. a home page that shows
        them itself; the space stays); bar_items: a callable giving the current page's items
        pinned above the credits (e.g. a status bar; [] on pages without it), bar_height: their height; parents: {page:
        the page Circle goes back to} for sub-pages (e.g. a details page -> its list; other pages go back to page 0, and
        page 0 leaves the app, as Android's back from a bottom-nav app); keep_circle: pages where Circle stays with
        the app (no back step: e.g. a game page that reads Circle with phone_pad_state(); the app leaves it itself
        with phone_page()); single: all pages in one screen, each a set
        of panels shown while ui.PAGE() is its index (a page change is a value write: no screen load, no flash; L1 / R1
        through the screen's tab control: the tab before / after, wrapping). Elements that come out the same on every
        page (e.g. a tab bar whose highlight is bound to ui.PAGE()) are kept once and keep their focus across pages."""
        assert slug.replace('_', '').isalnum() and slug.lower() == slug and len(slug) < 24, slug
        assert len(name.encode()) < 48, name
        assert glyph in GLYPHS, 'glyph must be one of phonekit.framework.GLYPHS: %r' % glyph
        assert card_art is None or card_art in GLYPHS, card_art
        self.name, self.slug, self.glyph, self.card, self.card_art = name, slug, glyph, card, card_art
        self.card_controls = card and card_controls
        self.header_color, self.background = header_color, background
        self.header_style = header_style
        self.title, self.header_bg = title or name, header_bg or background
        self.header_text_color, self.header_items = header_text_color or header_color, header_items
        self.footer_items, self.footer_height = footer_items, footer_height
        self.about, self.about_label, self._pages = about, about_label, {}
        self.credits, self.credits_color, self.credits_bg = list(credits), credits_color, credits_bg
        # several lines: a list of lines, each a credits list (e.g. [['PS5-MVFG by', ('x', '@them')], ['FruitBasket by', ...]])
        self.credit_lines = [list(c) for c in credits] if credits and isinstance(credits[0], list) else ([list(credits)] if credits else [])
        self.credits_h = CREDITS_H + (len(self.credit_lines) - 1) * CREDIT_LINE_H if self.credit_lines else 0
        self.no_credits = set(no_credits)
        self.tab_hotkey = tab_hotkey
        self.bar_items, self.bar_height = bar_items, bar_height
        self.parents, self.single = dict(parents or {}), single
        self.keep_circle = set(keep_circle)
        self.header = header   # False: no nav bar, the content takes the whole screen (a game; its own About / Back buttons)
        self.depends = list(depends)   # stores install these packages first (e.g. the payload this app controls)
        assert version and len(version) < 16 and '"' not in version, version
        self.version, self.requires = version, [tuple(r) for r in requires]
        self.description, self.depiction, self.changes = description, depiction, changes
        if len(description) > 95: print('warning: description is %d characters, stores show 95 (put the rest in depiction)' % len(description))
        self.author = author   # who made it (app.json: stores show it next to the version)
        self.game, self.req_game = game, -1
        if game:   # a requirement like any other: client.c reports it from the game's param.json
            assert len(game) < 16 and '"' not in game and game.replace('.', '').isdigit(), game
            self.req_game = len(self.requires)
            self.requires.append(('GTA VI %s' % '.'.join(str(int(x)) for x in game.split('.')), 'This app only works with that game version'))
        assert len(self.requires) <= 8 and all(len(r) == 2 for r in self.requires), requires
        self.root_tag = ''   # build(): '_<hash of the default layout>' - each build's screens get their own root name
        self._screen = None; self._variant = None; self.current_page = 0; self.pictures = []; self.icon_texture = None; self.pic_slots = {}
        self.icon_src = icon if icon and os.path.exists(icon) else None
        self.icon_corner = icon_corner
        if self.icon_src:
            # Keep the original glyph until the host has a dictionary. The icon goes AFTER
            # app.picture() slots, so the game's moving picture can still be slot zero.
            self.icon_texture = ui.HOME_ICON
        elif icon: print('icon %s not found: glyph %s instead' % (icon, glyph))
        ui.MODELS[:] = MODELS

    def screen(self, fn): self._screen = fn; return fn
    def variant(self, fn):
        """Decorator: fn(on) switches the layout to its variant (on=True) and back (e.g. a dark theme: set the colors).
        The build makes every page twice; app.c picks one with phone_variant(0 / 1). Both must have the same events."""
        self._variant = fn; return fn
    def page(self, n):
        """Decorator: fn() returns page n's content (1..ui.VPAGES-1, 1..ui.NPAGES-1 without single; ui.ABOUT replaces the
        SDK's About page). Single-screen apps: more than 8 pages need FruitBasket 0.2 (a requirement is added)."""
        assert 0 < n < (ui.VPAGES if self.single else ui.NPAGES), 'page %d' % n
        def deco(fn): self._pages[n] = fn; return fn
        return deco

    # ---- the SDK's About page and its header button ----
    def about_page(self):
        """The About page (App(about=...)): FruitBasket's look (phonekit.look.about)."""
        from . import look
        return look.about(self)
    def logo_image(self, name, label, size, x, color):
        """An image of the logo for a link's label (logo_kind) at the left (x), size units square; None if there's none."""
        kind = logo_kind(label); im = credit_logo(kind) if kind else None
        if im is None: return None
        return ui.image(name, self.picture(im, 128, fit=True, tex=picture.SHARED[kind]), ui.LP(size, size, ha='HALIGN_LEFT', va='VALIGN_CENTER', m=(x, 0, 0, 0)), color=color)
    def _focus_rect(self, focus_color):
        return (ui.rect('RECT_Focus', color=focus_color, radius=24, binding=ui.focus_binding()) if focus_color
                else ui.rect('RECT_Focus', style='WIDGET_FOCUS_ADORNMENT', radius=24, binding=ui.focus_binding()))
    def about_button(self, label=None, color=None, size=40, focus_color=None):
        """Header element: a focusable "About" at the top left; Cross shows the About page. focus_color: a fill
        behind it while focused (else the game's focus ring, which is white: invisible on a white header)."""
        return ui.panel('BTN_About_%d' % self.current_page, [self._focus_rect(focus_color),
                                      ui.label('TXT_About', label or self.about_label, 'WIDGET_SUBHEADER_TEXT', ui.CENTER(), color=color or self.header_text_color, size=size)],
                        ui.LP(180, 80, ha='HALIGN_LEFT', va='VALIGN_CENTER', m=(8, 0, 0, 0)), ui.page_link(ui.ABOUT, self.current_page))
    def back_button(self, label='Back', color=None, size=40, focus_color=None):
        """Header element on the About page: back to page 0."""
        return ui.panel('BTN_Back_%d' % self.current_page, [self._focus_rect(focus_color),
                                     ui.label('TXT_Back', label, 'WIDGET_SUBHEADER_TEXT', ui.CENTER(), color=color or self.header_text_color, size=size)],
                        ui.LP(180, 80, ha='HALIGN_LEFT', va='VALIGN_CENTER', m=(8, 0, 0, 0)), ui.page_link(0, self.current_page))

    def credits_row(self, size=24, color=None, center=False, line=0, top=None, col0=0):
        """The credits as one row (credits_strip's content; also for an app's own header): each label and logo at a
        fixed width from its text (labels sized by content were cut to "..." in a horizontal stack). line: which line
        of several; top: its offset from the strip's top (several lines), else centred; col0: the first label's width (the
        same on every line: the logos after it line up)."""
        c, items, x, H = color or self.credits_color, [], 0, int(size * 1.4)
        sfx = '_%d' % line if line else ''
        for i, it in enumerate(self.credit_lines[line] if self.credit_lines else []):
            logo, t = it if isinstance(it, tuple) else (None, it)
            x += 14 if i else 0
            if logo:
                tex = self.picture(credit_logo(logo), 128, fit=True, tex=picture.SHARED[logo]); L = int(size * 1.1)
                items.append(ui.image('IMG_Credit%d%s' % (i, sfx), tex, ui.LP(L, L, ha='HALIGN_LEFT', va='VALIGN_CENTER', m=(x, 0, 0, 0)), color=c)); x += L + 8
            t = t.upper() if not center else t; w = max(int(text_w(t, size)) + 8, col0 if i == 0 else 0)
            items.append(ui.label('TXT_Credit%d%s' % (i, sfx), t, 'WIDGET_SUBHEADER_TEXT', ui.LP(w, ha='HALIGN_LEFT', va='VALIGN_CENTER', m=(x, 0, 0, 0)), color=c, size=size)); x += w
        lp = ui.LP(x, H, ha='HALIGN_LEFT', va='VALIGN_TOP', m=(40, top, 0, 0)) if top is not None else \
             ui.LP(x, H, ha='HALIGN_CENTER' if center else 'HALIGN_LEFT', va='VALIGN_CENTER', m=None if center else (40, 0, 0, 0))
        return ui.panel('PAN_CreditsRow' + sfx, items, lp)
    def credits_strip(self):
        """The credits: one slim line pinned above the footer (tab bar), e.g. MADE BY [X] @NICKS_WORKS  [GitHub] HADOBEDO.
        Each logo is a shared texture (picture.SHARED): every app paints the same image into it."""
        bottom = self.footer_height if self.footer_items else 0
        n = len(self.credit_lines); y0 = (CREDITS_H - int(24 * 1.4)) // 2
        first = lambda l: (l[0][1] if isinstance(l[0], tuple) else l[0]).upper() if l else ''
        col0 = max(int(text_w(first(l), 24)) + 8 for l in self.credit_lines) if n > 1 else 0
        rows = [self.credits_row()] if n == 1 else [self.credits_row(line=i, top=y0 + i * CREDIT_LINE_H, col0=col0) for i in range(n)]
        return ui.panel('PAN_Credits', ([ui.rect('RECT_CreditsBg', color=self.credits_bg, lp=ui.FILL())] if self.credits_bg else []) + rows,
                        ui.LP(h=self.credits_h, va='VALIGN_BOTTOM', m=(0, 0, 0, bottom)))

    def picture(self, src, size=128, corner=0.0, fit=False, tex=None, slot=None):
        """An image (file path or PIL image) the app's screens can show: returns the name of the game texture it is
        painted into at runtime (use it as image()'s texture). size: the texture size to borrow (128 or 256 pixels
        square; picture.POOL); fit=True keeps a non-square image whole (centred on transparency). One app's pictures borrow distinct textures; two apps may pick the same one (the host paints it with the image of the app on screen).
        slot: a name for a picture app.c replaces at runtime (phone_picture(PIC_<SLOT>, ...)): src is what it shows
        until then; each slot has its own texture, the same one on every page. With src=None only committed
        frames use the texture, while on screen (PH_CAP_COMMIT_64K)."""
        if slot:
            if slot in self.pic_slots: return self.pictures[self.pic_slots[slot]][0]
            self.pic_slots[slot] = len(self.pictures); src = (slot, src)   # (never shared with an equal image)
        for p in self.pictures:            # the same image again (another page): the same texture
            if p[1:] == (src, corner, fit) and picture.POOL[p[0]][0] == size: return p[0]
        others = {t for s, ts in picture.RESERVED.items() if s != self.slug for t in ts} - set(picture.RESERVED.get(self.slug, []))
        used = {p[0] for p in self.pictures} | (set(picture.ICONS.values()) | set(picture.SHARED.values()) | others if tex is None else set())   # (icons, shared, other apps' reserved: theirs)
        mine = [t for t in picture.RESERVED.get(self.slug, []) if t not in used]
        tex = tex or next((t for t in mine + list(picture.POOL) if picture.POOL[t][0] == size and t not in used), None)
        assert tex, 'no free %d x %d texture in picture.POOL' % (size, size)
        self.pictures.append((tex, src, corner, fit)); return tex

    # ---- app_sandbox_main: the app screen (one copy per page) ----
    def page_list(self):
        """[(page number, builder)] in file order: page 0 first. The host indexes them densely (ui.PAGE_MAP)."""
        pages = dict(self._pages)
        if self.about and ui.ABOUT not in pages: pages[ui.ABOUT] = self.about_page
        return [(0, self._screen)] + sorted(pages.items())
    def app_screen(self, page=0, content_fn=None):
        self.current_page = page
        top, t = base_screen(); scr = t[0]
        set_text(kid(scr, 'Name'), 'SCRN_App_%s%s' % (''.join(w.capitalize() for w in self.slug.split('_')), self.root_tag))
        hdr = named(t, 'TXT_Header'); raw_text(hdr, self.title); set_text(kid(hdr, 'Color'), self.header_text_color)
        if self.header_style: set_text(kid(hdr, 'Style'), self.header_style)
        for c in hdr[3]:
            if c[0] == 'A' and c[1] == 'PointSize': c[3] = struct.pack('<q', 44)
        bg = self.background(page) if callable(self.background) else self.background      # a color, or page -> color
        hbg = self.header_bg(page) if callable(self.header_bg) else self.header_bg
        set_text(kid(named(t, 'RECT_Background'), 'Color'), bg); set_text(kid(named(t, 'RECT_Header'), 'Color'), hbg)
        grid = named(t, 'GRD_Content'); gk = kid(grid, 'Children')[3]
        # header items: in one full-width navigable in row 0 (no grid row), so Up from anywhere in the content reaches it
        hi = [] if not self.header else self.header_items() if self.header_items else [self.back_button() if page == ui.ABOUT else self.about_button()] if self.about else []
        # (a navigable only around something focusable: an empty one - a page whose header is just text - left the
        # page's rows stuck on the first one)
        focusable_in = lambda xs: bool(find(xs, lambda n: n[1] == 'Item' and attr(n, 'type') == 'uiScreenFocusableBehavior'))
        if hi and focusable_in(hi): gk.append(ui.panel('PAN_HeaderNav', hi, ui.FILL(), [ui.nav()]))
        elif hi: gk.extend(hi)
        if len(self.page_list()) > 1 or self.footer_items or self.header_items:
            # header, content and footer reachable with Up/Down: the grid navigates by position, the list no longer wraps
            # one flat position-based navigable per area, like the game's ATM screens: header / content / footer by position
            # (the content's last focus comes back when you return to it), and inside the content by position too
            grid[3].insert(1, ui.S('BehaviorSet', ui.S('Behaviors', ui.nav('NAV_FLAGS_RAYCAST NAV_FLAGS_RESTORE_FOCUS_ON_NAVIGABLE_NAV'))))
            # the list: Up / Down through its rows, no wrapping (its ends lead to the header and footer); scroll only to keep
            # one item past the focus in view (the game's lists: ScrollBoundry 1..3), smoothly
            # (as the game's payment app: the scroll viewer's navigable without NavData, the column in it navigable with
            # RESTORE_FOCUS_ON_NAVIGABLE_NAV, each group of rows a column with a navigable without NavData)
            sv = named(t, 'SV_Options'); drop(beh(sv, 'navigable'), 'NavData')
            kid(kid(named(t, 'SP_Options'), 'BehaviorSet'), 'Behaviors')[3].append(ui.nav('NAV_FLAGS_RESTORE_FOCUS_ON_NAVIGABLE_NAV'))
            i = sv[3].index(kid(sv, 'SpecializedLayoutParams')) + 1
            sv[3][i:i] = [AI('ScrollBoundryBegin', 1), AI('ScrollBoundryEnd', 1), AB('EnableMasking', True),
                          ui.V('MomentumType', 'EASE_quadratic_EO'), ui.V('MomentumDurationId', 'LONG_SMOOTH')]
        if not self.single:
            # Circle: one step back: page 0 leaves the app, a sub-page goes to its parent, any other page to page 0. The PAGE_<n>
            # event first (as the card's Triangle): the host arms the page before the load (and knows page 0 is next)
            b = beh(scr, 'back'); up = None if page == 0 else self.parents.get(page, 0)
            if page in self.keep_circle: kid(kid(scr, 'BehaviorSet'), 'Behaviors')[3].remove(b); b = None
            if b is not None: replace_op(b, flowop('exit_app' if up is None else ui.HOME_LINK if up == 0 else '%s%d' % (ui.PAGE_LINK, ui.PAGE_MAP.get(up, up))))
            if b is not None and up is not None:
                i = next(j for j, c in enumerate(b[3]) if c[0] == 'S' and c[1] == 'FlowOp')
                b[3].insert(i, ui.S('ScriptEventOp', ui.V('EventChannel', 'CELLPHONE'), ui.V('HashParameter', ui.goto(up))))
        if self.tab_hotkey and not self.single:   # L1 / R1 (the phone's tab keys; the message has no direction for us): the next tab,
            # tab_hotkey = how many tabs (pages 0..n-1); another page goes to page 0
            n = self.tab_hotkey if self.tab_hotkey is not True else 3; nx = page + 1 if page + 1 < n else 0
            kid(kid(scr, 'BehaviorSet'), 'Behaviors')[3].append(ui.ITEM('uiScreenHotkeyBehavior', ui.V('Name', 'tabs'),
                flowop(ui.HOME_LINK if nx == 0 else '%s%d' % (ui.PAGE_LINK, ui.PAGE_MAP.get(nx, nx))),
                ui.V('HintText', 'SM_CHANGE_TAB'), ui.V('Message', 'rage__fwuiInputMessageItemNavigatePage')))
        rows = kids(kid(kid(named(t, 'GRD_Content'), 'SpecializedLayoutParams'), 'rows'), 'Item')
        rows[0][3][0][3] = struct.pack('<d', 96.0 if self.header else 0.0); rows[1][3][0][3] = struct.pack('<d', 1184.0)   # slimmer header (fill weights); none: header=False
        bar = self.bar_items() if self.bar_items else []
        below = (self.footer_height if self.footer_items else 0) + self.credits_h + (self.bar_height if bar else 0)
        if below:                          # footer and credits: in the scroll viewer's grid row, bottom-aligned, over it
            sv = named(t, 'SV_Options'); dep = kid(sv, 'DependencyLayoutParams')
            kid(sv, 'LayoutParams')[3].insert(0, ui.AD('bottomMargin', float(below)))
            extra = (self.footer_items() if self.footer_items else []) + ([self.credits_strip()] if self.credits and page not in self.no_credits else []) + bar
            for it in extra:
                it[3].insert(next(i for i, c in enumerate(it[3]) if c[0] == 'S' and c[1] == 'Name'), copy.deepcopy(dep))
                kid(named(t, 'GRD_Content'), 'Children')[3].append(it)
        sp = named(t, 'SP_Options'); drop(sp, 'BindingSet')
        c = (content_fn or self._screen)(); csp = kid(c, 'SpecializedLayoutParams') if attr(c, 'type') == 'rage__fwuiStackPanel' else None
        if (csp and kid(c, 'LayoutParams') == ui.LP() and not kids(c, 'BehaviorSet')
                and not any(a[0] == 'S' and a[1] == 'orientation' for a in csp[3])):
            # a plain column: its items go straight into the list (the scroll viewer scrolls item by item, not the column)
            spp = kid(sp, 'SpecializedLayoutParams')
            spp[3] = [a for a in spp[3] if not (a[0] == 'A' and a[1] == 'padding')] + [a for a in csp[3] if a[0] == 'A' and a[1] == 'padding']
            insert_before(sp, 'SpecializedLayoutParams', kid(c, 'Children')); c = None
        if c is not None: insert_before(sp, 'SpecializedLayoutParams', CHILDREN(c))
        left = find(t, lambda n: n[1] == 'Path' and any(m in (text(n) or '') for m in ('UiSandboxApp', 'UiHomeScreenApp')))
        assert not left, [text(x) for x in left]
        return top, t

    def needs_page(self):
        """The screen shown while a requirement is missing (App(requires=...), phone_require())."""
        W = 640; rows = [ui.label('TXT_NeedsTitle', 'Needs', 'WIDGET_HEADER_TEXT', ui.LP(ha='HALIGN_CENTER', m=(0, 60, 0, 0)), color=self.header_color, size=64)]
        # one rich text: the requirements, each its name and (gray) where to get it; client.c puts the missing ones
        # alone in TEXT(0) (needs_text), this default lists them all
        rows.append(ui.label('TXT_NeedsList', needs_text(self.requires), 'WIDGET_HEADER_TEXT', ui.LP(W - 80, ha='HALIGN_CENTER', m=(0, 40, 0, 0)),
                             color='COLOR_PURE_WHITE', size=40, binding=ui.bind_text(ui.TEXT(0)), wrap=True, rich=True, halign='CENTER'))
        rows.append(ui.label('TXT_NeedsNote', 'Install it, then open this app again.', 'WIDGET_SUBHEADER_TEXT', ui.LP(ha='HALIGN_CENTER', m=(0, 48, 0, 0)), color='COLOR_TEXT_LIGHT_EMPHASIS_LOW', size=30))
        return ui.stack('STACK_Needs', rows, ui.LP(), padding=12)
    def _needs_screen(self):
        saved = self.about, self.header_items, self.footer_items, self.bar_items, dict(self._pages), list(ui.EVENTS)
        self.about = self.header_items = self.footer_items = self.bar_items = None; self._pages = {}
        try:
            top, t = self.app_screen(0, self.needs_page)
            assert not game_nodes(t); b = serialize(top, t); assert parse(b) == (top, t)
        finally:
            self.about, self.header_items, self.footer_items, self.bar_items, self._pages, ev = saved; ui.EVENTS[:] = ev
        return b
    def _single_screen(self, pl):
        """single=True: the pages' grid elements in one screen. An element the same on every page is kept once; the
        others are shown (alpha) and made focusable (Enabled) only while ui.PAGE() is their page's index."""
        ui.SINGLE = True
        try: trees = [self.app_screen(n, fn) for n, fn in pl]
        finally: ui.SINGLE = False
        top, t = trees[0]; scr = t[0]
        per = [kid(named(tt, 'GRD_Content'), 'Children')[3] for _, tt in trees]
        def links(el):                     # the element's LinkRequests (a BindingSet added if it has none)
            bs = kids(el, 'BindingSet')
            if not bs:
                i = next(j for j, c in enumerate(el[3]) if c[0] == 'S' and c[1] in ('RawText', 'Style', 'Name'))
                bs = [ui.S('BindingSet', ui.S('LinkRequests'))]; el[3].insert(i, bs[0])
            return kid(bs[0], 'LinkRequests')[3]
        done = set(); shown_on = []        # pages whose entry focus is placed (content first, then the header)
        def ix_focus(c, ix):
            if all(p in done for p in ix): return False
            def lit(x): return bool(find([x], lambda m: m[1] == 'Path' and text(m) == '^.^.BehaviorSet.Behaviors.focusable.Focused'))
            def is_nav(x): return any(attr(b, 'type') == 'uiScreenNavigationBehavior' for bs in kids(x, 'BehaviorSet') for b in kids(kid(bs, 'Behaviors'), 'Item'))
            def own(x): return any(attr(b, 'type') == 'uiScreenFocusableBehavior' for bs in kids(x, 'BehaviorSet') for b in kids(kid(bs, 'Behaviors'), 'Item'))
            # (not an element that can be hidden: its own Visible binding. Entering a page with the entry focus on a
            # hidden button left it half focused: Cross on the header's Settings also pressed the next button of the
            # row, FruityMusic's Prev on a game station, whose first row (shuffle) is hidden then)
            def hideable(x): return any(text(kid(kid(m, 'MemberPath'), 'Path')) == 'Visible' for b in kids(x, 'BindingSet') for m in kids(kid(b, 'LinkRequests'), 'Item'))
            hit = []
            def walk(n):
                if hit or n[0] != 'S' or n[1] in ('BindingSet', 'BehaviorSet'): return
                if n[1] == 'Item' and kids(n, 'Children') and is_nav(n):
                    ch = [x for x in kid(n, 'Children')[3] if x[0] == 'S' and x[1] == 'Item']
                    for j, x in enumerate(ch):
                        if hideable(x): continue
                        if own(x) and lit(x): hit.append((n, j)); return
                        walk(x)
                        if hit: return
                    return
                for x in n[3]: walk(x)
            walk(c)
            if not hit: return False
            nv, j = hit[0]; pages = [p for p in ix if p not in done]; done.update(pages)
            # setFocus on the navigable the button is a direct child of (the first row lit at once; Down from it still
            # went to the tab bar. Worse: on the page's scroll viewer, Down skipped rows and Home's link tiles; on the
            # screen's grid, by visible or by all buttons, the first row or Install wasn't selected)
            sf, sfb = ui.focus_on_enter(pages, j, FOCUS_NONE); bh = kid(kid(nv, 'BehaviorSet'), 'Behaviors')[3]
            # the TAKE flag on it, also on a plain column (nav(None)): without it a page entered from another (About, then
            # L1 / R1) left the selector on that page's hidden elements, and Cross went to them. (Adding NavData to a
            # column once changed how Up / Down moved: TAKE_FLAG_ON_COLUMNS = False goes back to columns without it)
            for n in bh:
                if n[0] == 'S' and attr(n, 'type') == 'uiScreenNavigationBehavior' and (kids(n, 'NavData') or TAKE_FLAG_ON_COLUMNS): ui.take_flag(n)
            bh.append(sf); links(nv).extend(kids(kid(sfb, 'LinkRequests'), 'Item'))
            return True
        def per_page(c, ix):               # c: shown on pages ix only (a run lo..hi)
            # Visible, not Alpha: a hidden element at alpha 0 kept the focus (the selector stayed on, and Left / Right went
            # to, a row of the page before); a disabled navigable kept it too
            i, lo, hi = ix[0], ix[0], ix[-1]
            if list(ix) != list(range(lo, hi + 1)): sys.exit('%s: shown on pages %s (not a run of pages)' % (text(kid(c, 'Name')), ix))
            def walk(n, element):          # elements (not behaviors / bindings): focusable and navigable ones renamed
                if n[0] != 'S': return
                if element and n[1] == 'Item' and kids(n, 'Name'):
                    bh = [b for bs in kids(n, 'BehaviorSet') for b in kids(kid(bs, 'Behaviors'), 'Item')]
                    if n is c or any(attr(b, 'type') in ('uiScreenNavigationBehavior', 'uiScreenFocusableBehavior') for b in bh):
                        set_text(kid(n, 'Name'), '%s_P%d' % (text(kid(n, 'Name')), i))
                for x in n[3]: walk(x, n[1] not in ('Behaviors', 'LinkRequests', 'BindingSet') and (element or n[1] == 'Children'))
            walk(c, True)
            # a page entered: its first highlighted button takes the selector (ui.focus_on_enter on the navigable it's a
            # direct child of; a container or a button without a highlight took nothing)
            if ix_focus(c, ix): pass
            has_vis = lambda e: any(text(kid(kid(x, 'MemberPath'), 'Path')) == 'Visible' for b in kids(e, 'BindingSet') for x in kids(kid(b, 'LinkRequests'), 'Item'))
            last = len(per) - 1        # (one compare per binding; a run from the first page or to the last needs one)
            conds = [(lo, None)] if lo == hi else [(lo, 'GREATER_EQUAL')] if hi == last else [(hi, 'LESS_EQUAL')] if lo == 0 \
                else [(lo, 'GREATER_EQUAL'), (hi, 'LESS_EQUAL')]
            for v, op in conds:
                if has_vis(c):             # (its own Visible: a panel around it)
                    dep = kids(c, 'DependencyLayoutParams'); drop(c, 'DependencyLayoutParams')
                    c = ui.panel('PAN_Page_%s' % text(kid(c, 'Name')), [c], ui.FILL()); c[3][1:1] = dep
                links(c).append(ui.bool_link('Visible', ui.PAGE(), v, op=op))
            return c
        # an element the same on several pages: one copy, shown on those pages (every binding counts: a value with more
        # than MAX_BINDINGS crashes the game when it changes)
        groups = {}
        for i, ch in enumerate(per):
            seen = {}
            for c in ch:
                k = (repr(c), seen.get(repr(c), 0)); seen[repr(c)] = k[1] + 1
                groups.setdefault(k, (c, []))[1].append(i)
        # drawing order as on a page: the shared elements before page 0's first own one (the background, the header bar)
        # under the pages, the rest (title, tab bar, credits) over them (all after them: a black background over the
        # content, which still took the input)
        every = [c for c, ix in groups.values() if len(ix) == len(per)]
        own0 = next((j for j, c in enumerate(per[0]) if not any(c is e for e in every)), len(per[0]))
        under = [c for c in per[0][:own0] if any(c is e for e in every)]
        mid = []
        for c, ix in groups.values():
            if len(ix) < len(per): c2 = per_page(copy.deepcopy(c), ix); mid.append(c2); shown_on.append((c2, set(ix)))
        allp = set(range(len(per)))
        rest = [c for c in every if not any(c is u for u in under)]
        # the header bar right over the pages' own backgrounds, under their titles and header buttons (with a background
        # per page, page 0's first own element is its background, so the shared bar went with the rest and covered them)
        def nm(c): return text(kid(c, 'Name')) if kids(c, 'Name') else ''
        bar = [c for c in rest if nm(c) == 'RECT_Header']
        if bar:
            rest = [c for c in rest if not any(c is b for b in bar)]
            bgs = [c for c in mid if nm(c).startswith('RECT_Background')]   # (one shown at a time: first, all of them)
            mid = bgs + bar + [c for c in mid if not nm(c).startswith('RECT_Background')]
        kid(named(t, 'GRD_Content'), 'Children')[3] = under + mid + rest
        shown_on[:0] = [(c, allp) for c in under]; shown_on.extend((c, allp) for c in rest + (bar if bar else []))
        def scr_links():
            bs = kids(scr, 'BindingSet')
            if not bs:
                i = next(j for j, c in enumerate(scr[3]) if c[0] == 'S' and c[1] == 'BehaviorSet') + 1
                bs = [ui.S('BindingSet', ui.S('LinkRequests'))]; scr[3].insert(i, bs[0])
            return kid(bs[0], 'LinkRequests')[3]
        # page colors: page 0's, with the other pages' over it while shown
        for nm, f in (('RECT_Background', self.background), ('RECT_Header', self.header_bg)):
            if not callable(f) or not find(t, lambda x: x[1] == 'Item' and kids(x, 'Name') and text(kid(x, 'Name')) == nm): continue   # (in the grid: per page already)
            cols = {}
            for i, (n, _) in enumerate(pl): cols.setdefault(f(n), []).append(i)
            r0 = named(t, nm); par = find(t, lambda x: x[1] == 'Children' and any(c is r0 for c in x[3]))[0]
            for k, (col, idx) in enumerate(cols.items()):
                if 0 in idx: continue
                r = copy.deepcopy(r0); set_text(kid(r, 'Name'), '%s%d' % (nm, k)); set_text(kid(r, 'Color'), col)
                links(r).append(kids(kid(ui.bind_alpha(ui.PAGE(), {i: 100 for i in idx}, default=0), 'LinkRequests'), 'Item')[0])
                par[3].insert(par[3].index(r0) + 1, r)
        # Circle: page 0 leaves the app (the screen's own back); page i posts its parent's PAGE_<n> (a sub-page: its
        # list; others: page 0)
        bb = kid(kid(scr, 'BehaviorSet'), 'Behaviors')[3]; b = beh(scr, 'back'); replace_op(b, flowop('exit_app'))
        if BACK_ENABLED: scr_links().append(ui.bool_link('BehaviorSet.Behaviors.back.Enabled', ui.PAGE(), -1 if pl[0][0] in self.keep_circle else 0))
        for i, (n, _) in enumerate(pl[1:] if BACK_ENABLED else [], 1):
            if n in self.keep_circle: continue   # (no back step on this page: Circle is the app's)
            b2 = copy.deepcopy(b); set_text(kid(b2, 'Name'), 'back%d' % i)
            up = self.parents.get(n, 0)
            replace_op(b2, ui.S('ScriptEventOp', ui.V('EventChannel', 'CELLPHONE'), ui.V('HashParameter', ui.UP if up == ui.UP else ui.goto(up))))
            bb.append(b2); scr_links().append(ui.bool_link('BehaviorSet.Behaviors.back%d.Enabled' % i, ui.PAGE(), i))
        if self.tab_hotkey:   # L1 / R1: the game's tab control (as its Payment tips screen) posts them with their own hashes
            bb.append(ui.ITEM('uiScreenTabControlBehavior', ui.V('Name', 'tabctl'),   # (the host: tab before / after)
                ui.S('DataEvent', ['A', 'type', 0x60, struct.pack('<H', 41) + b'rage__fwuiScreenInputScriptEventOperation'],
                     ui.V('EventChannel', 'CELLPHONE'), ui.V('HashParameter', 'PAGE_TAB')), AI('StartingTab', 0)))
            n = self.tab_hotkey if self.tab_hotkey is not True else 3   # (as the probe that ran fine: the tab count)
            scr_links().append(kids(kid(ui.bind_const('BehaviorSet.Behaviors.tabctl.TabCount', n), 'LinkRequests'), 'Item')[0])
        return top, t
    def _pages_bytes(self, pl, out, suffix):
        if self.single:
            top, t = self._single_screen(pl); _unique_focusables(t, 0); _spread_page(t); _binding_limit(t)
            g = game_nodes(t); assert not g, 'the screen has %d node(s) from game files, e.g. %r' % (len(g), g[0][0][:2])
            b = serialize(top, t); assert parse(b) == (top, t)
            if os.environ.get('GTA6_UI_DIR'): assert not _audit().check(b, 'screen', report=True), 'runs of game bytes'
            open(os.path.join(out, 'rbf', 'screen%s.rbf' % suffix), 'wb').write(b)
            return [b]
        bs = []
        for n, fn in pl:
            top, t = self.app_screen(n, fn); _unique_focusables(t, n); _binding_limit(t, 'page %d' % n, warn=True)
            g = game_nodes(t)   # cleanroom: an app screen is our own builders' output only (phonekit.game.G)
            assert not g, 'page %d has %d node(s) from game files (%s), e.g. %r' % (n, len(g), sorted(set(s for _, s in g)), g[0][0][:2])
            b = serialize(top, t); assert parse(b) == (top, t); bs.append(b)
            if os.environ.get('GTA6_UI_DIR'):   # with the game files at hand: no run of game bytes (tools/audit.py)
                bad = _audit().check(b, 'page %d' % n, report=True)
                assert not bad, 'page %d: %d run(s) of game bytes' % (n, len(bad))
            open(os.path.join(out, 'rbf', 'screen%s%s.rbf' % (suffix, '' if n == 0 else '_p%d' % n)), 'wb').write(b)
        return bs
    def _app_json(self, path):
        json.dump({'name': self.name, 'slug': self.slug, 'version': self.version, 'fruitbasket': FB_VERSION, 'sdk': FB_SDK_VERSION,
                   'description': self.description, **({'depiction': self.depiction} if self.depiction else {}), 'changes': self.changes, **({'author': self.author} if self.author else {}),
                   'requires': [{'name': a, 'url': b} for a, b in self.requires], 'depends': self.depends, **({'game': self.game} if self.game else {})}, open(path, 'w'), indent=1)

    # ---- build ----
    def build(self, out):
        """Write out/screen.h (the app's screen: our own bytes), out/app_gen.h and out/rbf/screen.rbf."""
        assert self._screen, 'no @app.screen'
        os.makedirs(os.path.join(out, 'rbf'), exist_ok=True)
        del ui.EVENTS[:]; del ui.LINKS[:]
        pl = self.page_list(); mp = ui.VPAGES if self.single else ui.NPAGES; assert len(pl) <= mp, 'at most %d pages' % mp
        if len(pl) > ui.NPAGES: ui.EXT.add('%d pages' % len(pl))
        ui.PAGE_MAP.clear(); ui.PAGE_MAP.update({n: i for i, (n, _) in enumerate(pl)})
        # the game keeps what it resolved for a screen (by its file and root element name) for the whole session: another
        # build under the same root name made it exit (0x8b, a fault in a binding's value copy). Each build's root
        # name ends in a hash of its default layout (its variants: the same name; its Needs screen: another)
        self.root_tag = ''; b0 = b''.join(self._pages_bytes(pl, out, ''))
        self.root_tag = '_%08x' % (zlib.crc32(b0) & 0xffffffff); del ui.EVENTS[:]; del ui.LINKS[:]
        bs = self._pages_bytes(pl, out, '')
        bv = []
        if self._variant:      # the variant: the same pages again, built with fn(True)
            ev = list(ui.EVENTS); pics = list(self.pictures); del ui.EVENTS[:]
            self._variant(True)
            try: bv = self._pages_bytes(pl, out, '_v1')
            finally: self._variant(False)
            assert ui.EVENTS == ev, 'the variant must have the same events (in the same order)'
            assert self.pictures == pics, 'the variant must use the same pictures'
        b = b''.join(bs); vb = b''.join(bv) or b'\0'
        assert len(ui.EVENTS) <= MAX_EVENTS, 'at most %d events per app' % MAX_EVENTS
        if len(ui.EVENTS) > 32: ui.EXT.add('%d events' % len(ui.EVENTS))
        self.req_host = -1
        rows = any(ui.ROWS.values())   # a list (ui.list_view): the host's row models (PH_CAP_ROWS), unless required=False
        if ui.EXT or rows:   # what an older FruitBasket can't show: the app shows its Needs screen there (client.c: the host's caps)
            v = ROWS_VERSION if rows else EXT_VERSION
            print('needs FruitBasket %s: %s' % (v, ', '.join(sorted(ui.EXT) + (['a list'] if rows else []))))
            self.req_host = len(self.requires); self.requires.append(('FruitBasket %s' % v, 'github.com/hadobedo/FruitBasket'))
            assert len(self.requires) <= 8
        open(os.path.join(out, 'screen.h'), 'w').write('// generated by phonekit (layout.py)\n#include <stdint.h>\n'
            'static const uint8_t APP_SCREEN[%d] = {%s};\n#define APP_NPAGES %d\n'
            'static const uint32_t APP_PAGE_SIZE[APP_NPAGES] = {%s};\n' % (len(b), ','.join(str(x) for x in b), len(bs), ','.join(str(len(x)) for x in bs)))
        open(os.path.join(out, 'screen.h'), 'a').write('#define APP_HAS_VARIANT %d\n__attribute__((unused)) static const uint8_t APP_SCREEN_V1[%d] = {%s};\n'
            '__attribute__((unused)) static const uint32_t APP_PAGE_SIZE_V1[APP_NPAGES] = {%s};\n'
            % (bool(bv), len(vb), ','.join(str(x) for x in vb), ','.join(str(len(x)) for x in bv) if bv else ','.join('0' for _ in bs)))
        tag = self.root_tag; self.root_tag = tag + 'n'
        try: nb = self._needs_screen() if self.requires else b'\0'
        finally: self.root_tag = tag
        open(os.path.join(out, 'screen.h'), 'a').write('#define APP_NREQ %d\n__attribute__((unused)) static const uint8_t APP_NEEDS_SCREEN[%d] = {%s};\n'
            % (len(self.requires), len(nb), ','.join(str(x) for x in nb)))
        if self.requires: open(os.path.join(out, 'rbf', 'screen_needs.rbf'), 'wb').write(nb); print('%-18s %6d bytes' % ('needs screen', len(nb)))
        self._app_json(os.path.join(out, 'app.json'))
        ib = os.path.join(out, 'icon.bc7')   # the icon for stores (FruitBasket's lists): 128 x 128 BC7, rounded
        if self.icon_src: open(ib, 'wb').write(picture.bc7(picture.load_rgba(self.icon_src, 128, 128, 0.22)))
        elif os.path.exists(ib): os.remove(ib)
        self._app_h(os.path.join(out, 'app_gen.h')); self._pictures_h(os.path.join(out, 'pictures.h'))
        print('%-18s %6d bytes (%d pages: %s)' % ('app screen', len(b), len(bs), ' '.join(str(len(x)) for x in bs)))
        print('events:', ', '.join('%s %08x' % (e, joaat(e.lower())) for e in ui.EVENTS) or '-')
        if self.req_host >= 0: self.requires.pop()   # (built again: added again)
    def _app_h(self, path):
        q = lambda s: '"%s"' % s.replace('\\', '\\\\').replace('"', '\\"')
        ev = ui.EVENTS
        L = ['// generated by phonekit from layout.py - do not edit', '#pragma once', '#include <stdint.h>',
             '#define APP_NAME %s' % q(self.name), '#define APP_SLUG %s' % q(self.slug), '#define APP_VERSION %s' % q(self.version), '#define APP_GLYPH %d' % GLYPHS.index(self.glyph), '#define APP_CARD %d' % (bool(self.card) | (2 if self.card_controls else 0)),
             '#define APP_CARD_ART %d' % (GLYPHS.index(self.card_art) + 1 if self.card_art else 0),
             'enum { %s };' % ', '.join(['EV_%s' % e for e in ev] + ['APP_NEVENTS']),
             '__attribute__((unused)) static const uint32_t APP_EVENT_HASH[APP_NEVENTS + 1] = {%s};' % ', '.join(['0x%08xu' % joaat(e.lower()) for e in ev] + ['0']),
             '__attribute__((unused)) static const char *const APP_EVENTS[APP_NEVENTS + 1] = {%s};' % ', '.join([q(e) for e in ev] + ['0'])]
        L.append('#define APP_NLINKS %d' % len(ui.LINKS))
        L.append('#define APP_SINGLE %d' % bool(self.single))
        L.append('__attribute__((unused)) static const char *const APP_REQS[%d][2] = {%s};   // (the Needs screen: name, where)' % (max(len(self.requires), 1),
                 ', '.join('{%s, %s}' % (q(a), q(b)) for a, b in self.requires) or '{0}'))
        L.append('#define APP_HAS_REQS 1')
        L.append('#define APP_REQ_HOST %d   // requirement index of FruitBasket %s (APP_HOST_CAPS), -1: any host' % (self.req_host, ROWS_VERSION if any(ui.ROWS.values()) else EXT_VERSION))
        L.append('#define APP_HOST_CAPS (PH_CAP_EXT%s)   // what that host has' % (' | PH_CAP_ROWS' if any(ui.ROWS.values()) else ''))
        L.append('#define APP_HAS_LIST %d   // ui.list_view: the client sends its rows (phone_list_*)' % bool(ui.ROWS))
        if self.game: L.append('#define APP_GAME %s   // App(game=...): the build phone_game_write() is for' % q(self.game))
        L.append('#define APP_REQ_GAME %d   // requirement index of that game build, -1: none' % self.req_game)
        L.append('#define APP_TAGGED 1   // its screens\' root names carry the build (host: a new build shows at once)')
        L.append('#define APP_TABS %d' % (0 if not self.tab_hotkey else 3 if self.tab_hotkey is True else self.tab_hotkey))
        L.append('__attribute__((unused)) static const struct { int ev; const char *url; } APP_LINKS[%d] = {%s};' % (max(len(ui.LINKS), 1),
                 ', '.join('{EV_LINK%d, %s}' % (i, q(u)) for i, u in enumerate(ui.LINKS)) or '{-1, 0}'))
        L += ['#define PIC_%s %d   // phone_picture(): %d x %d BC7, %d bytes' % (n.upper(), i, picture.POOL[self.pictures[i][0]][0], picture.POOL[self.pictures[i][0]][1],
              picture.POOL[self.pictures[i][0]][0] * picture.POOL[self.pictures[i][0]][1]) for n, i in self.pic_slots.items()]
        open(path, 'w').write('\n'.join(L) + '\n')

    def _pictures_h(self, path):
        """pictures.h: each picture encoded for its texture (derived from the app's image files: never commit)."""
        L = ['// generated by phonekit from layout.py (the app\'s own images) - do not edit', '#include <stdint.h>',
             'struct app_pic { uint64_t key; uint16_t w, h; uint8_t fmt; uint32_t size; const uint8_t *data; };']
        ents = []
        pictures = list(self.pictures)
        if self.icon_src:
            legacy = 'radio_mudclub' if self.slug == 'fruitbasket' else picture.ICONS.get(self.slug)
            if legacy and any(tex == legacy for tex, *_ in pictures): legacy = None
            L.append('#define APP_ICON_GLYPH %d' % GLYPHS.index(legacy or self.glyph))
            pictures.append((legacy, self.icon_src, self.icon_corner, False))
        for i, (tex, src, corner, fit) in enumerate(pictures):
            w, h, fmt = picture.POOL[tex] if tex else (256, 256, picture.FMT_BC7); assert fmt == picture.FMT_BC7
            if isinstance(src, tuple) and src[1] is None:
                ents.append('{0x%016xull, %d, %d, 0x%02x, %d, 0}' % (picture.key(tex), w, h, fmt, w * h))
                continue
            if isinstance(src, tuple): src = src[1]   # a slot's first image
            b = picture.bc7(picture.load_rgba(src, w, h, corner, fit))
            L.append('static const uint8_t PIC%d[%d] = {%s};' % (i, len(b), ','.join(str(x) for x in b)))
            ents.append('{0x%016xull, %d, %d, 0x%02x, %d, PIC%d}' % (picture.key(tex) if tex else 0, w, h, fmt, len(b), i))
            print('picture %s -> %s (%dx%d BC7, %d bytes)' % (os.path.basename(src) if isinstance(src, str) else 'image', 'home icon' if i == len(self.pictures) else tex, w, h, len(b)))
        L.append('#define APP_NPICS %d' % len(ents))
        L.append('__attribute__((unused)) static const struct app_pic APP_PICS[%d] = {%s};' % (max(len(ents), 1), ', '.join(ents) or '{0}'))
        open(path, 'w').write('\n'.join(L) + '\n')

    def main(self):
        """layout.py entry point: python3 layout.py <out dir>"""
        self.build(os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else 'build'))
