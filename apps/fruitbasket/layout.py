#!/usr/bin/env python3
"""FruitBasket: the package manager (a homage to Cydia: its iOS 7 look, its Debian-style repos). Pages (the tab bar): 0 Home,
1 Apps (every app your sources offer, updates first, then newest), 2 Installed, 3 Sources; 4 / 5 an app's details (Cross
on a row of Apps / Installed: its Install / Update / Uninstall buttons). Values (app.c):
  pages 1-3: TEXT(0) the rows' left column (name, then description and version in gray: rich text), TEXT(1) the right
             column (action, size; the range under the rows);
  page 5 (README): TEXT(0) "Page n of m", TEXT(1) / (2), (4) / (5), (6) / (7), (8) / (9) a heading and its text, INT(4) / INT(5) 1
  while there's a Previous / Next; page 4: TEXT(0) the app's name, TEXT(4) its depiction (rich text, wrapped; its own: no list text in it), TEXT(7) the rest of it in full, TEXT(8) how it loads, TEXT(6) what's new (TEXT(9) the rest in full, its developer);
  page 4: TEXT(2) the line under the name (version, size, source; what's going on while it installs), INT(0) / INT(1)
  its download (KB); INT(1) is 0 on pages 1-3 (the rows' Left / Right);
  INT(2): bit 0 (lists) checking the sources / (details) its download, 1 dark mode, 5 updates (the Installed badge); bits 2-4 the rows filled (1-3), on 4-5
  bits 2-3 the main button (0 not available, 1 Install, 2 Update, 3 Reinstall), 4 removable, 6 confirm the uninstall;
  page 4: INT(5) / INT(6) 1 while Install-Update-Reinstall / Uninstall can be pressed; page 2: INT(5) 1 while there are updates."""
import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '../../sdk/layout'))
from phonekit import App
from phonekit.app import CREDITS_H, text_w
from phonekit.ui import *
from phonekit import look
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
from author import ABOUT, AUTHOR, CREDITS

K = 2.7
def pt(v): return int(round(v * K))
# Dark (the default) and light (the variant: phone_variant(1)); iOS 7's grouped tables in each
DARK = dict(BG='COLOR_PURE_BLACK', CELL='COLOR_BACKGROUND_XDARK',   # (COLOR_GRAY_XXDARK is see-through in game)
            HAIR='COLOR_GRAY_XDARK', HILITE='COLOR_GRAY_XDARK',
            INK='COLOR_PURE_WHITE', GRAY='COLOR_TEXT_LIGHT_EMPHASIS_MEDIUM')
LIGHT = dict(BG='COLOR_BACKGROUND_LIGHT', CELL='COLOR_PURE_WHITE', HAIR='COLOR_GRAY_XLIGHT', HILITE='COLOR_GRAY_XXLIGHT',
             INK='COLOR_PURE_BLACK', GRAY='COLOR_TEXT_DARK_EMPHASIS_MEDIUM')
LINK = 'COLOR_PHONE_OS_BLUE'
TAB_GRAY = 'COLOR_GRAY_MID'
globals().update(DARK)

DEFAULT_SOURCE = 'github.com/hadobedo/FruitBasket-repo'   # app.c DEFAULT_SOURCE
TITLES = {0: 'FruitBasket', 1: 'Apps', 2: 'Installed', 3: 'Sources', 4: 'Details', 5: 'README', 6: 'Settings'}
PARENT = {4: UP, 5: 4, 6: 0}         # details: back to the list it was opened from (Apps or Installed); its README: to it
V2 = range(128)                # INT(2)'s values
INC_ON, INC_OFF = 2000000, 2000001   # INT(0) on the details pages: the INCLUDES switch (app.c)
HERE = os.path.dirname(os.path.abspath(__file__))
ICON = os.path.join(HERE, 'icon.png')
TAB_H = pt(49)
ROWS = 6                      # list rows (app.c ROWS): 0-2 in TEXT(0) / TEXT(1), 3-5 in TEXT(4) / TEXT(5)
LIST_PT = 34; LINE = 46       # a line of game text is ~1.34 x the point size (measured: 51 units at 38 pt)
ROW_H = 4 * LINE              # name, description, payloads, a gap line (the text columns step through the rows line by line)
ROW_TOP = 18                  # the text's and the icon's top in a row
W = 864

# ---- tab icons: drawn here (white masks, tinted by the tab bar) ----
def tab_icon(kind):
    from PIL import Image, ImageDraw
    S = 512; im = Image.new('RGBA', (S, S), (0, 0, 0, 0)); d = ImageDraw.Draw(im); w = (255, 255, 255, 255); L = 34
    if kind == 'home':
        d.line([(86, 250), (256, 96), (426, 250)], fill=w, width=L, joint='curve')
        d.rounded_rectangle((130, 236, 382, 420), 24, outline=w, width=L)
        d.rectangle((222, 316, 290, 420), fill=w)
    elif kind == 'apps':      # a download: an arrow into a tray
        d.line([(256, 70), (256, 320)], fill=w, width=L)
        d.polygon([(160, 236), (352, 236), (256, 340)], fill=w)
        d.line([(96, 300), (96, 420), (416, 420), (416, 300)], fill=w, width=L, joint='curve')
    elif kind == 'sources':   # a stack of three discs
        for y in (90, 200, 310):
            d.rounded_rectangle((96, y, 416, y + 112), 56, outline=w, width=L)
    elif kind == 'back':      # a chevron
        d.line([(330, 80), (160, 256), (330, 432)], fill=w, width=48, joint='curve')
    elif kind == 'dark':      # a crescent
        d.ellipse((86, 86, 426, 426), fill=w); d.ellipse((196, 40, 500, 344), fill=(0, 0, 0, 0))
    else:                     # installed: four app squares
        for x in (100, 276):
            for y in (100, 276):
                d.rounded_rectangle((x, y, x + 136, y + 136), 34, outline=w, width=L)
    return im
TABS = [('Home', 'home'), ('Apps', 'apps'), ('Installed', 'installed'), ('Sources', 'sources')]

def tab_bar():
    """iOS 7 tab bar: white, hairline on top, focusable items that switch pages; the current one blue. The same on every
    page (the highlight follows PAGE(): a details page lights its list's tab), so it keeps its focus across pages."""
    w = 864 // len(TABS); items = []
    for i, (label_, kind) in enumerate(TABS):
        badge = [rect('RECT_Badge', color='COLOR_VALUE_NEGATIVE', radius=12, lp=LP(24, 24, ha='HALIGN_CENTER', m=(pt(26), pt(2), 0, 0)),
                      binding=bind_alpha(INT(2), {v: 100 for v in V2 if v & 32}, default=0))] if kind == 'installed' else []   # updates
        def look(cur): return [image('IMG_Tab', app.picture(tab_icon(kind), 128, fit=True), LP(pt(30), pt(30), ha='HALIGN_CENTER', m=(0, pt(4), 0, 0)), color=LINK if cur else TAB_GRAY),
                               label('TXT_Tab', label_, 'WIDGET_SUBHEADER_TEXT', LP(ha='HALIGN_CENTER', va='VALIGN_BOTTOM', m=(0, 0, 0, pt(2))), color=LINK if cur else TAB_GRAY, size=pt(10))]
        on = panel('PAN_On', look(True), FILL(), binding=bind_alpha(PAGE(), {i: 100}, default=0))   # the current tab: blue over the gray (one binding)
        items.append(panel('TAB_%d' % i, [rect('RECT_Hilite', color=HILITE, lp=FILL(), binding=focus_binding())] + look(False) + [on] + badge, LP(w, TAB_H), page_link(i)))
    tabs = stack('STACK_Tabs', items, LP(ha='HALIGN_CENTER'), horizontal=True, padding=0, behaviors=[row_nav(restore=True)])   # (the page entered takes the selector)
    return [panel('PAN_TabBar', [rect('RECT_TabBg', color=CELL, lp=FILL()), rect('RECT_TabTop', color=HAIR, lp=LP(h=3)), tabs], LP(h=TAB_H, va='VALIGN_BOTTOM'))]

def nav_items():
    """The nav bar: the page's title; Apps and Sources have Refresh on the left (as Cydia's Changes), details pages
    a back button to their list."""
    n = app.current_page
    out = [label('TXT_Title', TITLES[n], 'WIDGET_HEADER_TEXT', CENTER(), color=INK, size=44)]
    def btn(t, w, beh, text_=None, binding=None): return panel('BTN_%s_%d' % (t, n), [rect('RECT_Hilite', color=HILITE, radius=24, lp=FILL(), binding=focus_binding()),
                                     label('TXT_' + t, text_ or t, 'WIDGET_SUBHEADER_TEXT', CENTER(), color=LINK, size=pt(17))], LP(w, 80), beh, binding)
    if n in (1, 3):
        a = btn('Refresh', 250, [focusable(), selectable(event('FB_REFRESH'))])   # "Checking..." while it checks (INT(2) bit 0)
        lbl = a[3][-1][3][-1]; lbl[3].insert(1, bind_alpha(INT(2), {v: 100 for v in V2 if not v & 1}, default=0))
        a[3][-1][3].append(label('TXT_Checking', 'Checking\u2026', 'WIDGET_SUBHEADER_TEXT', CENTER(), color=GRAY, size=pt(17),
                                 binding=bind_alpha(INT(2), {v: 100 for v in V2 if v & 1}, default=0)))
        out.append(stack('STACK_Bar', [a], LP(ha='HALIGN_LEFT', va='VALIGN_CENTER', m=(pt(8), 0, 0, 0)), horizontal=True, padding=0, behaviors=[row_nav()]))
    if n == 2:   # Installed: Update All on the right, dimmed while there's nothing to update (INT(2) bit 5)
        a = btn('UpdateAll', 300, [focusable(), selectable(event('FB_UPDATE_ALL'))], 'Update All', binding=enabled_if(INT(5)))   # (Cross off while there's nothing: INT(5) 0)
        lbl = a[3][-1][3][-1]
        lbl[3].insert(1, bind_alpha(INT(2), {v: 100 for v in V2 if v & 32}, default=35))
        out.append(stack('STACK_Bar', [a], LP(ha='HALIGN_RIGHT', va='VALIGN_CENTER', m=(0, 0, pt(8), 0)), horizontal=True, padding=0, behaviors=[row_nav()]))
    if n == 0:   # Home: Settings (app audio) on the right
        a = btn('Settings', 250, page_link(6, n))
        out.append(stack('STACK_Bar', [a], LP(ha='HALIGN_RIGHT', va='VALIGN_CENTER', m=(0, 0, pt(8), 0)), horizontal=True, padding=0, behaviors=[row_nav()]))
    if n in PARENT:
        t = 'Back'
        a = panel('BTN_Back_%d' % n, [rect('RECT_Hilite', color=HILITE, radius=24, lp=FILL(), binding=focus_binding()),
                  image('IMG_Back', app.picture(tab_icon('back'), 128, fit=True), LP(pt(14), pt(20), ha='HALIGN_LEFT', va='VALIGN_CENTER', m=(pt(6), 0, 0, 0)), color=LINK),
                  label('TXT_Back', t, 'WIDGET_SUBHEADER_TEXT', LP(ha='HALIGN_LEFT', va='VALIGN_CENTER', m=(pt(24), 0, 0, 0)), color=LINK, size=pt(17))],
                  LP(pt(30) + int(text_w(t, pt(17))), 80), [focusable(), selectable(UP)])
        out.append(stack('STACK_Bar', [a], LP(ha='HALIGN_LEFT', va='VALIGN_CENTER', m=(pt(4), 0, 0, 0)), horizontal=True, padding=0, behaviors=[row_nav()]))
    return out

META_PT = pt(13)                 # the line under a details page's name (app.c META_PT)

app = App(author=AUTHOR, name='FruitBasket', slug='fruitbasket', glyph='APP_ICON_CRYPTO_SMALL', icon=ICON, title=' ', header_style='WIDGET_HEADER_TEXT', header_color=INK,
          header_bg=CELL, background=lambda n: BG if n == 0 else CELL, header_items=nav_items, footer_items=tab_bar, footer_height=TAB_H,
          version='0.2.9', description='Get apps for the GTA VI phone', credits=CREDITS, credits_color=GRAY, tab_hotkey=len(TABS),
          parents=PARENT, no_credits=(0,))   # Home has them under its welcome line

LIGHT_ON = False
@app.variant
def light(on):
    globals().update(LIGHT if on else DARK); globals()['LIGHT_ON'] = on
    app.header_color = app.header_text_color = INK; app.header_bg = CELL; app.credits_color = GRAY

# ---- Home: grouped cells ----
def hair(name, lp=None): return rect(name, color=HAIR, lp=lp or LP(h=3))
def cell(name, text_, sub=None, value=None, chevron=False, behaviors=None, sep=True):
    """A grouped-table row: white, gray while focused, text (+ a gray second line), a gray value on the right, >."""
    h = pt(58) if sub else pt(44); x = pt(15)
    k = [rect('RECT_Cell', color=CELL, lp=FILL()), rect('RECT_Hilite', color=HILITE, lp=FILL(), binding=focus_binding())]
    if sub:
        k += [label('TXT_Cell', text_, 'WIDGET_SUBHEADER_TEXT', LP(ha='HALIGN_LEFT', m=(x, pt(8), pt(30), 0)), color=INK, size=pt(17), ellipsis=True, fit=True),
              label('TXT_Sub', sub, 'WIDGET_SUBHEADER_TEXT', LP(ha='HALIGN_LEFT', va='VALIGN_BOTTOM', m=(x, 0, pt(30), pt(8))), color=GRAY, size=pt(12), ellipsis=True, fit=True)]
    else: k.append(label('TXT_Cell', text_, 'WIDGET_SUBHEADER_TEXT', LP(ha='HALIGN_LEFT', va='VALIGN_CENTER', m=(x, 0, pt(30), 0)), color=INK, size=pt(17)))
    if value: k.append(label('TXT_Value', value, 'WIDGET_SUBHEADER_TEXT', LP(ha='HALIGN_RIGHT', va='VALIGN_CENTER', m=(0, 0, pt(32) if chevron else pt(15), 0)), color=GRAY, size=pt(17)))
    if chevron: k.append(label('TXT_Chevron', '>', 'WIDGET_SUBHEADER_TEXT', LP(ha='HALIGN_RIGHT', va='VALIGN_CENTER', m=(0, 0, pt(15), 0)), color=HAIR, size=pt(17)))
    if sep: k.append(hair('RECT_Sep', LP(h=3, va='VALIGN_BOTTOM', m=(x, 0, 0, 0))))
    return panel(name, k, LP(h=h), behaviors or [focusable(), selectable(event('FB_NOP'))])
def group(name, rows):
    """A grouped section: hairline, rows (the last one built with sep=False), hairline."""
    return stack('GRP_' + name, [hair('RECT_Top')] + rows + [hair('RECT_Bottom')], LP(), padding=0, behaviors=[nav(None)])
def header(t): return label('TXT_Section', t.upper(), 'WIDGET_SUBHEADER_TEXT', LP(ha='HALIGN_LEFT', m=(pt(15), pt(22), 0, pt(7))), color=GRAY, size=pt(14))
def gap(h=18): return rect('RECT_Gap', color=BG, lp=LP(h=pt(h)))
TILE_H = pt(58); HALF = 864 // 2
def tile(name, text_, sub=None, icon=None, behaviors=None, logo=None):
    """Half a row (Cydia's paired cells): an icon (or a link's logo: logo=its label), a title and a gray second line."""
    lg = app.logo_image('IMG_Tile', logo, pt(26), pt(15), LINK) if logo else None
    x = pt(15) + (pt(36) if icon or lg else 0)
    k = [rect('RECT_Cell', color=CELL, lp=FILL()), rect('RECT_Hilite', color=HILITE, lp=FILL(), binding=focus_binding())]
    if icon: k.append(image('IMG_Tile', app.picture(tab_icon(icon), 128, fit=True), LP(pt(26), pt(26), ha='HALIGN_LEFT', va='VALIGN_CENTER', m=(pt(15), 0, 0, 0)), color=LINK))
    if lg: k.append(lg)
    if sub: k += [label('TXT_Cell', text_, 'WIDGET_SUBHEADER_TEXT', LP(ha='HALIGN_LEFT', m=(x, pt(8), pt(8), 0)), color=INK, size=pt(17), ellipsis=True, fit=True),
                  label('TXT_Sub', sub, 'WIDGET_SUBHEADER_TEXT', LP(ha='HALIGN_LEFT', va='VALIGN_BOTTOM', m=(x, 0, pt(8), pt(8))), color=GRAY, size=pt(12), ellipsis=True, fit=True)]
    else: k.append(label('TXT_Cell', text_, 'WIDGET_SUBHEADER_TEXT', LP(ha='HALIGN_LEFT', va='VALIGN_CENTER', m=(x, 0, pt(8), 0)), color=INK, size=pt(17), ellipsis=True, fit=True))
    return panel(name, k, LP(HALF - 2, TILE_H, ha='HALIGN_LEFT'), behaviors or [focusable(), selectable(event('FB_NOP'))])
def pair(name, a, b, sep=True, behaviors=(), binding=None):
    """Two tiles side by side, a hairline between (a horizontal stack: Left / Right between them)."""
    row = stack('PAIR_' + name, [a, rect('RECT_Mid', color=HAIR, lp=LP(3, TILE_H)), b], LP(h=TILE_H), horizontal=True, padding=0,
                behaviors=[row_nav() if not behaviors else take_flag(row_nav())] + list(behaviors), binding=binding)
    return [row, hair('RECT_Sep', LP(h=3, m=(pt(15), 0, 0, 0)))] if sep else [row]

@app.screen
def home():
    logo = image('IMG_Logo', app.icon_texture, LP(pt(60), pt(60), ha='HALIGN_LEFT', va='VALIGN_CENTER', m=(pt(25), 0, 0, 0))) if app.icon_texture \
        else rect('RECT_Logo', color='COLOR_GRAY_MID', radius=pt(13), lp=LP(pt(60), pt(60), ha='HALIGN_LEFT', va='VALIGN_CENTER', m=(pt(25), 0, 0, 0)))
    welcome = panel('PAN_Welcome', [logo, stack('STACK_Welcome', [
        label('TXT_Welcome', 'Welcome to FruitBasket', 'WIDGET_SUBHEADER_TEXT', LP(ha='HALIGN_CENTER'), color=INK, size=pt(18)),
        app.credits_row(size=26, color=GRAY, center=True)],
        LP(ha='HALIGN_STRETCH', va='VALIGN_CENTER', m=(pt(95), 0, pt(16), 0)), padding=8)], LP(h=pt(64), m=(0, pt(10), 0, pt(10))), [focusable()])
    # focusable (no highlight) in a navigable of its own: Up from the first row scrolls back to the top (a bare
    # focusable beside the navigable groups was skipped)
    welcome = stack('STACK_Top', [welcome], LP(), padding=0, behaviors=[nav(None)])
    L = ABOUT['links']
    def social(i): return tile('CELL_Link%d' % i, L[i][0], L[i][1], logo=L[i][0], behaviors=[focusable(), selectable(link(L[i][2]))])   # Cross: the browser
    body = [welcome,
            group('Start', pair('Start', tile('CELL_GetApps', 'Get Apps', icon='apps', behaviors=page_link(1, 0)),
                                         tile('CELL_Installed', 'Installed', icon='installed', behaviors=page_link(2, 0)), sep=False)),
            header('Credits'),
            group('Links', pair('Links0', social(0), social(1)) + pair('Links1', social(2), social(3), sep=False)),
            gap(),
            group('Version', [cell('CELL_Version', 'FruitBasket v%s' % app.version, 'Inspired by Cydia (saurik)', sep=False)]),
            look.made_with(color=LINK, hilite=HILITE)]
    return stack('STACK_Home', body, LP(), padding=0)

# ---- Apps / Installed / Sources: ROWS rows over two text columns (app.c render_list): the left column (names, and in
# gray each app's description and version), the right (Get / Update / progress, sizes; texts: list_page). Cross on a row: its
# details (page 4 / 5). Left / Right on a row: the previous / next ROWS.
ICON = 104; TX = pt(15) + ICON + 28       # (app.c COL_W = W - TX - pt(15))
def app_tile():
    """A row's picture until app.c paints the app's own icon (the repo's icon.bc7) into it: a blue rounded tile."""
    from PIL import Image, ImageDraw
    S = 512; im = Image.new('RGBA', (S, S), (0, 0, 0, 0)); ImageDraw.Draw(im).rounded_rectangle((0, 0, S - 1, S - 1), int(S * 0.22), fill=(10, 132, 255, 255))
    g = tab_icon('installed').resize((300, 300), Image.LANCZOS); im.alpha_composite(g, (106, 106)); return im
def open_page(n):
    """Cross: page n (the host shows it)."""
    return selectable(goto(n))
def on_focus(ev): return ITEM('uiFocusedScriptEventBehavior', V('Name', 'focus'), V('EventChannel', 'CELLPHONE'), V('HashParameter', event(ev)))
def list_page():
    p = app.current_page; rows = []
    details = 4 if p in (1, 2) else None   # (Apps and Installed: the same rows, one copy in the screen)
    for i in range(ROWS):
        shown = lambda: bind_alpha(INT(2), {v: 100 for v in V2 if ((v >> 2) & 7) > i}, default=0)   # INT(2) bits 2-4: rows filled
        lp = LP(ICON, ICON, ha='HALIGN_LEFT', va='VALIGN_TOP', m=(pt(15), ROW_TOP + 8, 0, 0))
        k = [rect('RECT_RowHi', color=HILITE, lp=FILL(), binding=focus_binding()),
             image('IMG_Icon', app.picture(app_tile(), 128, slot='ROW%d' % i), lp, color='COLOR_PURE_WHITE', binding=shown()),
             hair('RECT_Sep', LP(h=3, va='VALIGN_BOTTOM', m=(TX, 0, 0, 0)))]
        # focus tells app.c which row (the details page shows its app); Cross opens the details
        beh = [focusable(), on_focus('FB_ROW%d' % i), open_page(details) if details else selectable(event('FB_OPEN')), adjustable(event('FB_PAGE'))]
        # Left / Right page the list only while a list is shown: a hidden row the selector left keeps its adjustable,
        # which took Left / Right on Home and the details page. INT(1) is 0 on pages 1-3 (app.c; the meter's max elsewhere):
        # one binding a row (two on FPAGE put it at 20)
        on = S('BindingSet', S('LinkRequests', bool_link('BehaviorSet.Behaviors.adjust.Enabled', INT(1), 0, op='LESS_EQUAL')))
        rows.append(panel('BTN_Row_%d' % i, k, LP(W, ROW_H), beh, binding=on))
    col = stack('STACK_Rows', rows, LP(W, ROW_H * ROWS, va='VALIGN_TOP'), padding=0, behaviors=[nav(None)])
    def text(name, color, t, ha='LEFT', top=0):   # (a text is 511 bytes: rows 0-2 in one pair of columns, 3-5 in another)
        return label(name, ' ', 'WIDGET_SUBHEADER_TEXT', LP(W - TX - pt(15), ha='HALIGN_LEFT', va='VALIGN_TOP', m=(TX, ROW_TOP + top, 0, 0)),
                     color=color, size=LIST_PT, halign=ha, binding=bind_text(TEXT(t)), rich=True)
    h = ROWS // 2 * ROW_H
    return panel('PAN_List', [col, text('TXT_Left', GRAY, 0), text('TXT_Right', GRAY, 1, ha='RIGHT'),
                              text('TXT_Left2', GRAY, 4, top=h), text('TXT_Right2', GRAY, 5, ha='RIGHT', top=h)], LP(W, ROW_H * ROWS + 2 * LINE))

@app.page(1)
def apps():
    return list_page()

@app.page(2)
def installed():
    return list_page()

@app.page(3)
def sources():
    return list_page()

# ---- an app's details: its icon and name, Install / Update / Reinstall, Uninstall, then what it is (app.c render_details)
DICON = 150; DX = pt(15) + DICON + 32
DETAIL_PT = pt(20); BODY_PT = pt(14); BODY_LINES = 10   # (app.c NAME_W, NAME_PT, BODY_*)
def details_page():
    n = app.current_page
    def when(f):      # shown while f(INT(2)): the shorter list of values, the rest by the default
        on = [v for v in V2 if f(v)]
        if 2 * len(on) <= len(V2): return lambda: bind_alpha(INT(2), {v: 100 for v in on}, default=0)
        return lambda: bind_alpha(INT(2), {v: 0 for v in V2 if not f(v)}, default=100)
    main = lambda v: (v >> 2) & 3; rem = lambda v: v & 16; conf = lambda v: v & 64
    def action(name, ev, variants):
        """Half a row (as Home's tiles) with a centred label per state (shown by INT(2))."""
        k = [rect('RECT_Cell', color=CELL, lp=FILL()), rect('RECT_Hilite', color=HILITE, lp=FILL(), binding=focus_binding())]
        k += [label('TXT_%s%d' % (name, j), t, 'WIDGET_SUBHEADER_TEXT', CENTER(), color=c, size=pt(17), binding=when(f)()) for j, (t, c, f) in enumerate(variants)]
        # Cross does nothing while it's unavailable (INT(5) / INT(6) 0: the game's selectable behavior turned off)
        return panel('BTN_%s' % name, k, LP(HALF - 2, TILE_H, ha='HALIGN_LEFT'), [focusable(), selectable(event(ev))],
                     binding=enabled_if(INT(5 if name == 'Main' else 6)))
    # the icon, and beside it the name and the line under it, both wrapped (up to two lines each: app.c fits them),
    # centred on the icon; the row grows with them (a horizontal stack: its height is its tallest child's)
    IW = W - DX - pt(15)
    icon = image('IMG_Detail', app.picture(app_tile(), 128, slot='DETAIL'), LP(DICON, DICON, ha='HALIGN_LEFT', va='VALIGN_CENTER'), color='COLOR_PURE_WHITE')
    info = stack('STACK_DetailInfo', [
        label('TXT_Name', ' ', 'WIDGET_SUBHEADER_TEXT', LP(IW, ha='HALIGN_LEFT'), color=INK, size=DETAIL_PT, binding=bind_text(TEXT(0)), wrap=True, rich=True),
        label('TXT_Meta', ' ', 'WIDGET_SUBHEADER_TEXT', LP(IW, ha='HALIGN_LEFT', m=(0, 6, 0, 0)), color=GRAY, size=META_PT, binding=bind_text(TEXT(2)), wrap=True, rich=True),
        panel('PAN_Progress', [meter('METER_Progress', IW, 8, color=LINK, binding=bind_meter(INT(0), INT(1)))],
              LP(IW, 8, ha='HALIGN_LEFT', m=(0, 16, 0, 0)), binding=when(lambda v: v & 1)())],
        LP(IW, ha='HALIGN_LEFT', va='VALIGN_CENTER'), padding=0)
    # focusable (no highlight) in a navigable of its own, as Home's welcome: the page scrolls only as far as the focus,
    # so without it Up stopped at Install / Uninstall with the icon and name scrolled away. The page opens here (the
    # top, nothing lit); Down goes to Install
    top = stack('STACK_DetailTop', [icon, info], LP(m=(pt(15), pt(15), pt(15), pt(15))), horizontal=True, padding=32)
    top = stack('STACK_DetailHead', [panel('PAN_DetailTop', [top], LP(), [focusable()])], LP(), padding=0, behaviors=[nav(None)])
    buttons = group('Actions', pair('Actions', a=
        action('Main', 'FB_MAIN', [('Install', LINK, lambda v: main(v) == 1), ('Update', LINK, lambda v: main(v) == 2),
                                   ('Reinstall', LINK, lambda v: main(v) == 3), ('Unavailable', GRAY, lambda v: main(v) == 0)]),
        b=action('Remove', 'FB_REMOVE', [('Uninstall', 'COLOR_VALUE_NEGATIVE', lambda v: rem(v) and not conf(v)),
                                       ('Confirm', 'COLOR_VALUE_NEGATIVE', lambda v: rem(v) and conf(v)),
                                       ('Uninstall', HAIR, lambda v: not rem(v))]), sep=False))
    # the depiction sized by its text (a fixed height centred the lines in it), then its size and source under the line
    # (two texts: a long one in full goes on in TEXT(7), then how it loads and "less"; Cross: "more" / "less", app.c)
    # how it loads (TEXT(8)) under it, small and gray
    body = panel('PAN_Body', [rect('RECT_Cell', color=CELL, lp=FILL()), rect('RECT_Hilite', color=HILITE, lp=FILL(), binding=focus_binding()),
        stack('STACK_BodyText', [
        label('TXT_Body', ' ', 'WIDGET_SUBHEADER_TEXT', LP(W - 2 * pt(15), ha='HALIGN_LEFT', m=(pt(15), pt(10), 0, 0)),
              color=INK, size=BODY_PT, binding=bind_text(TEXT(4)), wrap=True, rich=True),
        label('TXT_Body2', ' ', 'WIDGET_SUBHEADER_TEXT', LP(W - 2 * pt(15), ha='HALIGN_LEFT', m=(pt(15), 0, 0, 0)),
              color=INK, size=BODY_PT, binding=bind_text(TEXT(7)), wrap=True, rich=True),
        label('TXT_How', ' ', 'WIDGET_SUBHEADER_TEXT', LP(W - 2 * pt(15), ha='HALIGN_LEFT', m=(pt(15), pt(8), 0, pt(12))),
              color=GRAY, size=pt(12), binding=bind_text(TEXT(8)), wrap=True, rich=True)], LP(), padding=0)],
        LP(), [focusable(), selectable(event('FB_MORE'))])   # focusable: Down scrolls to it
    # WHAT'S NEW and DEVELOPER under it, a text of their own (TEXT(6)) so the depiction keeps all 511 bytes of TEXT(4)
    # (long notes: "more" / "less" as the depiction, the rest and DEVELOPER in TEXT(9))
    news = panel('PAN_News', [rect('RECT_Cell', color=CELL, lp=FILL()), rect('RECT_Hilite', color=HILITE, lp=FILL(), binding=focus_binding()),
        stack('STACK_NewsText', [
        label('TXT_News', ' ', 'WIDGET_SUBHEADER_TEXT', LP(W - 2 * pt(15), ha='HALIGN_LEFT', m=(pt(15), pt(10), 0, 0)),
              color=INK, size=BODY_PT, binding=bind_text(TEXT(6)), wrap=True, rich=True),
        label('TXT_News2', ' ', 'WIDGET_SUBHEADER_TEXT', LP(W - 2 * pt(15), ha='HALIGN_LEFT', m=(pt(15), 0, 0, pt(12))),
              color=INK, size=BODY_PT, binding=bind_text(TEXT(9)), wrap=True, rich=True)], LP(), padding=0)],
        LP(), [focusable(), selectable(event('FB_NEWS'))])
    # INCLUDES (always there, "None" without a payload: shown by a value app.c set as the page opened, it took the focus
    # off Install and left it on a hidden list row): its payload's name and version (TEXT(1)) with an On / Off switch,
    # then smaller and dim its path, when it loads, how it stops (TEXT(5)). Cross on the row: payload_toggle. The switch
    # shows INT(0): INC_ON / INC_OFF (else, e.g. a download's KB or no payload, neither). Lines (not wrapped) in a
    # fixed-height row: a wrapped label sized by its text was cut to "INCLUDE..."
    x = pt(15); NPT, SPT = pt(14), pt(12); NL, SL = int(1.55 * NPT), int(1.55 * SPT); IH = NL + 3 * SL + 2 * pt(10)
    def sw_part(name, color, value, radius, lp): return rect(name, color=color, radius=radius, lp=lp, binding=bind_alpha(INT(0), {value: 100}, default=0))
    k = 48; knob_lp = lambda right: LP(k, k, ha='HALIGN_RIGHT' if right else 'HALIGN_LEFT', va='VALIGN_CENTER', m=(0, 0, 4, 0) if right else (4, 0, 0, 0))
    sw = panel('PAN_IncSwitch', [sw_part('RECT_IncOff', 'COLOR_GRAY_MID', INC_OFF, 28, FILL()), sw_part('RECT_IncOn', LINK, INC_ON, 28, FILL()),
                                 sw_part('RECT_IncKnobOff', 'COLOR_PURE_WHITE', INC_OFF, k // 2, knob_lp(False)),
                                 sw_part('RECT_IncKnobOn', 'COLOR_PURE_WHITE', INC_ON, k // 2, knob_lp(True))],
               LP(96, 56, ha='HALIGN_RIGHT', va='VALIGN_TOP', m=(0, pt(10) + (NL - 56) // 2, x, 0)))
    row = panel('PAN_Inc', [rect('RECT_Cell', color=CELL, lp=FILL()), rect('RECT_Hilite', color=HILITE, lp=FILL(), binding=focus_binding()),
        label('TXT_Inc', ' ', 'WIDGET_SUBHEADER_TEXT', LP(W - 2 * x - 96 - pt(10), NL, ha='HALIGN_LEFT', va='VALIGN_TOP', m=(x, pt(10), 0, 0)), color=INK, size=NPT, binding=bind_text(TEXT(1)), rich=True),
        label('TXT_IncSub', ' ', 'WIDGET_SUBHEADER_TEXT', LP(W - 2 * x, 3 * SL, ha='HALIGN_LEFT', va='VALIGN_TOP', m=(x, pt(10) + NL, 0, 0)), color=GRAY, size=SPT, binding=bind_text(TEXT(5)), rich=True),
        sw], LP(h=IH), [focusable(), selectable(event('FB_INC'))])
    # its own navigable group beside the depiction's (inside that one, next to the depiction's focusable panel, Down
    # never reached the row: a navigable's children are one kind)
    inc = stack('GRP_Inc', [header('Includes'), hair('RECT_Top'), row, hair('RECT_Bottom')], LP(), padding=0, behaviors=[nav(None)])
    # What's New in a navigable group of its own, as Includes (in the depiction's, Down never reached a second panel)
    news = stack('GRP_News', [news, hair('RECT_Bottom')], LP(), padding=0, behaviors=[nav(None)])
    body = stack('GRP_Body', [hair('RECT_Top'), body], LP(), padding=0, behaviors=[nav(None)])
    # README: a row opening page 5 (app.c says "No README" there when the store has none)
    readme = group('Readme', [cell('CELL_Readme', 'README', chevron=True, behaviors=[focusable(), open_page(5)], sep=False)])
    # (4 parts: past 4 children the page's stack showed none of the rest)
    return stack('STACK_Details', [top, buttons, stack('STACK_Texts', [body, news], LP(), padding=0),
                                   stack('STACK_More', [readme, inc], LP(), padding=0)], LP(), padding=0)

# ---- README (page 5): the app's README (the store's Readme file), a page of it at a time ----
RD = [(1, 2), (4, 5), (6, 7), (8, 9)]   # (heading, text) of each section on a page (app.c RD)
def readme_page():
    secs = []
    for i, (h, b) in enumerate(RD):
        k = [label('TXT_RdHead', ' ', 'WIDGET_HEADER_TEXT', LP(W - 2 * pt(15), ha='HALIGN_LEFT', m=(pt(15), pt(12), 0, 0)),
                   color=INK, size=pt(19), binding=bind_text(TEXT(h)), wrap=True, rich=True),
             label('TXT_RdBody', ' ', 'WIDGET_SUBHEADER_TEXT', LP(W - 2 * pt(15), ha='HALIGN_LEFT', m=(pt(15), pt(6), 0, pt(6))),
                   color=INK, size=BODY_PT, binding=bind_text(TEXT(b)), wrap=True, rich=True)]
        # focusable, each in a navigable of its own (Down reaches the next one: the page scrolls as far as the focus)
        secs.append(stack('GRP_Rd%d' % i, [panel('PAN_Rd%d' % i, [stack('STACK_Rd', k, LP(), padding=0)], LP(), [focusable()])],
                          LP(), padding=0, behaviors=[nav(None)]))
    # the page of pages (TEXT(0)), Previous / Next (INT(4) / INT(5) 1: there is one; gray and off when not)
    def flip(name, ev, t, bit):
        k = [rect('RECT_Cell', color=CELL, lp=FILL()), rect('RECT_Hilite', color=HILITE, lp=FILL(), binding=focus_binding()),
             label('TXT_' + name, t, 'WIDGET_SUBHEADER_TEXT', CENTER(), color=LINK, size=pt(17), binding=bind_alpha(INT(bit), {1: 100}, default=30))]
        return panel('BTN_' + name, k, LP(HALF - 2, TILE_H, ha='HALIGN_LEFT'), [focusable(), selectable(event(ev))], binding=enabled_if(INT(bit)))
    count = label('TXT_RdCount', ' ', 'WIDGET_SUBHEADER_TEXT', LP(ha='HALIGN_CENTER', m=(0, pt(16), 0, pt(8))), color=GRAY, size=pt(13), binding=bind_text(TEXT(0)))
    pager = group('Pager', pair('Pager', a=flip('Prev', 'FB_RD_PREV', '\u2039 Previous', 4), b=flip('Next', 'FB_RD_NEXT', 'Next \u203a', 5), sep=False))
    return stack('STACK_Readme', secs + [count, pager], LP(), padding=0)

@app.page(4)
def app_details():
    return details_page()

@app.page(5)
def app_readme():
    return readme_page()

# Settings: TEXT(2) / TEXT(0) TV and controller volume, TEXT(4) and INT(6) / INT(1) the controller delay; Dark Mode (INT(2) bit 1).
@app.page(6)
def app_audio():
    x, d = pt(15), 56
    def footnote(t):
        return label('TXT_Foot', t, 'WIDGET_SUBHEADER_TEXT', LP(W - 2*x, ha='HALIGN_LEFT', m=(x, 10, 0, 0)),
                     color=GRAY, size=30, wrap=True)
    def section(t):
        return label('TXT_Section', t, 'WIDGET_SUBHEADER_TEXT', LP(ha='HALIGN_LEFT', m=(x, 22, 0, 10)), color=GRAY, size=32)
    def row(name, ev, title, controls, binding=None, visible=None, slider=False):
        k = [rect('RECT_Cell', color=CELL, lp=FILL()), rect('RECT_Hilite', color=HILITE, lp=FILL(), binding=focus_binding()),
             label('TXT_' + name, title, 'WIDGET_SUBHEADER_TEXT',
                   LP(W - 2*x - 120 if binding else None, ha='HALIGN_LEFT', va='VALIGN_TOP' if slider else 'VALIGN_CENTER',
                      m=(x, 10 if slider else 0, 0, 0)), color=INK, size=40, binding=binding, ellipsis=True)]
        btn = panel('CELL_' + name, k + controls, LP(h=144 if slider else 94), [focusable(), selectable(event(ev)), adjustable(ev)])
        return stack('STACK_' + name, [btn, hair('RECT_Sep', LP(h=3, m=(x, 0, 0, 0)))], LP(), padding=0,
                     behaviors=[nav(None)], binding=visible)
    def key(g, lp):
        return panel('PAN_Key', [rect('RECT_KeyBg', color=HAIR, radius=d//2, lp=FILL()),
                                 rect('RECT_KeyHi', color=LINK, radius=d//2, lp=FILL(), binding=focus_binding()),
                                 label('TXT_Key', g, 'WIDGET_HEADER_TEXT', CENTER(), color=INK, size=42)], lp)
    def step(name, ev, title, slot, vw=180):
        def at(r): return LP(d, d, ha='HALIGN_RIGHT', va='VALIGN_CENTER', m=(0, 0, r, 0))
        return row(name, ev, title, [key('−', at(x + d + vw)),
                   label('TXT_Value', ' ', 'WIDGET_SUBHEADER_TEXT', LP(vw, ha='HALIGN_RIGHT', va='VALIGN_CENTER', m=(0, 0, x+d, 0)),
                         color=GRAY, size=40, halign='CENTER', binding=bind_text(TEXT(slot))),
                   key('+', at(x))])
    tw = W - 2*(x + d + 20)
    delay = row('Delay', 'FB_AUDIO_DELAY', 'Controller delay', [
        label('TXT_Value', ' ', 'WIDGET_SUBHEADER_TEXT', LP(ha='HALIGN_RIGHT', m=(0, 10, x, 0)), color=GRAY, size=40, binding=bind_text(TEXT(4))),
        key('−', LP(d, d, ha='HALIGN_LEFT', m=(x, 74, 0, 0))),
        meter('METER_Delay', tw, 10, color=LINK, binding=bind_meter(INT(6), INT(1)), lp=LP(tw, 10, ha='HALIGN_LEFT', m=(x+d+20, 97, 0, 0))),
        key('+', LP(d, d, ha='HALIGN_RIGHT', m=(0, 74, x, 0)))], slider=True)
    rows = [section('VOLUME'), step('TV', 'FB_AUDIO_TV', 'TV', 2), step('Pad', 'FB_AUDIO_PAD', 'Controller', 0),
            gap(6), delay, footnote("Holds the controller back so it lines up with the TV. Same as FruityMusic's Controller delay."),
            section('DISPLAY'), row('Dark', 'FB_DARK', 'Dark Mode', [switch('Dark', lambda: bind_alpha(INT(2), {v: 100 for v in V2 if v & 2}, default=0), on_color=LINK,
                                                                     lp=LP(96, 56, ha='HALIGN_RIGHT', va='VALIGN_CENTER', m=(0, 0, x, 0)))])]
    return panel('PAN_Audio', [rect('RECT_AudioBg', color=BG, lp=FILL()), stack('STACK_Audio', rows, LP(), padding=0)], LP())

if __name__ == '__main__':
    app.main()
