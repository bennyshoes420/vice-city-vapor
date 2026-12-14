"""FruitBasket's look for any app: iOS 7 grouped tables (a homage to Cydia), a nav bar with the page's title and a tab
bar with drawn icons. Dark (black page, near-black cells, white text, blue links).

    from phonekit import look
    app = App(..., **look.app_args())
    look.use(app, tabs=[('Home', 'home'), ...])       # tab bar (optional), nav bar with About
    ... look.group('Main', [look.cell('ROW_A', 'Name', value='On', ev='MY_EV'), ...]) ...

Sizes are iOS points (pt(v): game units). apps/hello and apps/mvfg use it; apps/fruitbasket has its own copy (with a
light mode)."""
from . import ui
from . import picture as ui_picture
from .ui import LP, FILL, CENTER, rect, label, panel, stack, image, focusable, selectable, adjustable, event, bind_alpha, \
    bind_text, focus_binding, merge, page_link, row_nav, nav, shown_if, enabled_if

K = 2.7
def pt(v): return int(round(v * K))
BG, CELL = 'COLOR_PURE_BLACK', 'COLOR_BACKGROUND_XDARK'   # (COLOR_GRAY_XXDARK is see-through in game)
HAIR = HILITE = 'COLOR_GRAY_XDARK'
INK, GRAY = 'COLOR_PURE_WHITE', 'COLOR_TEXT_LIGHT_EMPHASIS_MEDIUM'
LINK, RED, TAB_GRAY = 'COLOR_PHONE_OS_BLUE', 'COLOR_VALUE_NEGATIVE', 'COLOR_GRAY_MID'
TAB_H = pt(49)
W = 864

def app_args(tabs=0):
    """App(...) arguments for the look: page backgrounds, the nav bar (its title comes from use()), credits color."""
    a = dict(title=' ', header_style='WIDGET_HEADER_TEXT', header_color=INK, header_text_color=INK, header_bg=CELL,
             background=BG, credits_color=GRAY)
    if tabs: a.update(footer_height=TAB_H, tab_hotkey=tabs)
    return a

# ---- icons: white masks (tinted where drawn) ----
def icon(kind):
    from PIL import Image, ImageDraw
    S = 512; im = Image.new('RGBA', (S, S), (0, 0, 0, 0)); d = ImageDraw.Draw(im); w = (255, 255, 255, 255); L = 34
    if kind == 'home':
        d.line([(86, 250), (256, 96), (426, 250)], fill=w, width=L, joint='curve')
        d.rounded_rectangle((130, 236, 382, 420), 24, outline=w, width=L)
        d.rectangle((222, 316, 290, 420), fill=w)
    elif kind == 'back':      # a chevron
        d.line([(330, 80), (160, 256), (330, 432)], fill=w, width=48, joint='curve')
    elif kind == 'sparkle':   # a four-point star
        import math
        pts = []
        for i in range(720):
            a = 2 * math.pi * i / 720; c, s = math.cos(a), math.sin(a)
            pts.append((256 + 190 * math.copysign(abs(c) ** 3.2, c), 256 + 190 * math.copysign(abs(s) ** 3.2, s)))
        d.polygon(pts, fill=w)
    elif kind == 'sliders':   # three tracks, a knob on each
        for y, x in ((130, 330), (256, 170), (382, 290)):
            d.line([(80, y), (432, y)], fill=w, width=L)
            d.ellipse((x - 46, y - 46, x + 46, y + 46), fill=w)
    elif kind == 'patch':     # a bandage: a bar on the diagonal, four holes
        d.polygon([(150, 470), (42, 362), (362, 42), (470, 150)], fill=w)
        for x, y in ((236, 236), (276, 276), (236, 276), (276, 236)): d.ellipse((x - 14, y - 14, x + 14, y + 14), fill=(0, 0, 0, 0))
    elif kind == 'expand':    # four corner arrows
        for sx, sy in ((1, 1), (-1, 1), (1, -1), (-1, -1)):
            cx, cy = 256 + sx * 170, 256 + sy * 170
            d.line([(cx, cy), (cx - sx * 110, cy)], fill=w, width=L); d.line([(cx, cy), (cx, cy - sy * 110)], fill=w, width=L)
            d.line([(cx - sx * 20, cy - sy * 20), (256 + sx * 50, 256 + sy * 50)], fill=w, width=L)
    elif kind == 'info':      # an i in a ring
        d.ellipse((60, 60, 452, 452), outline=w, width=L); d.ellipse((232, 140, 280, 188), fill=w); d.rectangle((236, 222, 276, 372), fill=w)
    else:                     # apps: four squares
        for x in (100, 276):
            for y in (100, 276):
                d.rounded_rectangle((x, y, x + 136, y + 136), 34, outline=w, width=L)
    return im

# ---- the bars ----
def tab_bar(app, tabs):
    """The tab bar: [(label, icon kind)]; the current tab blue (it follows the page value, so the bar is the same on
    every page and keeps its focus), the others gray."""
    w = W // len(tabs); items = []
    for i, (label_, kind) in enumerate(tabs):
        def look_(cur): return [image('IMG_Tab', app.picture(icon(kind), 128, fit=True), LP(pt(30), pt(30), ha='HALIGN_CENTER', m=(0, pt(4), 0, 0)), color=LINK if cur else TAB_GRAY),
                                label('TXT_Tab', label_, 'WIDGET_SUBHEADER_TEXT', LP(ha='HALIGN_CENTER', va='VALIGN_BOTTOM', m=(0, 0, 0, pt(2))), color=LINK if cur else TAB_GRAY, size=pt(10))]
        on = panel('PAN_On', look_(True), FILL(), binding=bind_alpha(ui.PAGE(), {i: 100}, default=0))
        items.append(panel('TAB_%d' % i, [rect('RECT_Hilite', color=HILITE, lp=FILL(), binding=focus_binding())] + look_(False) + [on], LP(w, TAB_H), page_link(i)))
    tabs_ = stack('STACK_Tabs', items, LP(ha='HALIGN_CENTER'), horizontal=True, padding=0, behaviors=[row_nav(restore=True)])
    return [panel('PAN_TabBar', [rect('RECT_TabBg', color=CELL, lp=FILL()), rect('RECT_TabTop', color=HAIR, lp=LP(h=3)), tabs_], LP(h=TAB_H, va='VALIGN_BOTTOM'))]

def bar_button(app, name, text_, behaviors, right=False, chevron=False, enabled=None, off_selectable=False):
    """A blue text button in the nav bar (left, or right); chevron: a back arrow before it. enabled (ui.button's):
    gray while it's off, and Cross does nothing then (off_selectable=True: only gray)."""
    from .app import text_w
    k = [rect('RECT_Hilite', color=HILITE, radius=24, lp=FILL(), binding=focus_binding())]
    if chevron: k.append(image('IMG_Back', app.picture(icon('back'), 128, fit=True, tex=ui_picture.SHARED['back']), LP(pt(14), pt(20), ha='HALIGN_LEFT', va='VALIGN_CENTER', m=(pt(6), 0, 0, 0)), color=LINK))
    tlp = lambda: LP(ha='HALIGN_LEFT', va='VALIGN_CENTER', m=(pt(24) if chevron else pt(10), 0, 0, 0))
    if enabled is None: k.append(label('TXT_' + name, text_, 'WIDGET_SUBHEADER_TEXT', tlp(), color=LINK, size=pt(17)))
    else: k += [label('TXT_' + name, text_, 'WIDGET_SUBHEADER_TEXT', tlp(), color=LINK, size=pt(17), binding=shown_if(enabled)),
                label('TXT_%sOff' % name, text_, 'WIDGET_SUBHEADER_TEXT', tlp(), color=GRAY, size=pt(17), binding=shown_if(enabled, off=True))]
    btn = panel('BTN_%s_%d' % (name, app.current_page), k, LP((pt(30) if chevron else pt(20)) + int(text_w(text_, pt(17))), 80), behaviors,
                binding=enabled_if(enabled) if enabled is not None and not off_selectable else None)
    return stack('STACK_Bar' + ('R' if right else 'L'), [btn], LP(ha='HALIGN_RIGHT' if right else 'HALIGN_LEFT', va='VALIGN_CENTER', m=(0, 0, pt(8), 0) if right else (pt(4), 0, 0, 0)),
                 horizontal=True, padding=0, behaviors=[row_nav()])

def use(app, titles, tabs=None):
    """Nav bar (titles: {page: title}; About on the right, Back on the About page) and the tab bar (tabs)."""
    def nav_items():
        n = app.current_page
        out = [label('TXT_Title', titles.get(n, app.about_label if n == ui.ABOUT else app.name), 'WIDGET_HEADER_TEXT', CENTER(), color=INK, size=44)]
        if n == ui.ABOUT: out.append(bar_button(app, 'Back', 'Back', [focusable(), selectable(ui.UP)], chevron=True))
        elif app.about: out.append(bar_button(app, 'About', app.about_label, page_link(ui.ABOUT, n), right=True))
        return out
    app.header_items = nav_items
    if tabs:
        app.footer_items = lambda: tab_bar(app, tabs)

# ---- grouped tables ----
def hair(name, lp=None): return rect(name, color=HAIR, lp=lp or LP(h=3))
def section(name, text_):
    """A section's gray caps title above a group."""
    return label(name, text_.upper(), 'WIDGET_SUBHEADER_TEXT', LP(ha='HALIGN_LEFT', m=(pt(15), pt(18), 0, pt(6))), color=GRAY, size=pt(13))
def cell(name, text_, sub=None, value=None, value_binding=None, text_color=None, ev=None, adjust=False, sep=True, focus=True, h=None,
         enabled=None, off_selectable=False):
    """A grouped-table row: text (+ a gray second line), a gray value on the right (static, or value_binding:
    bind_text(...)), gray while focused. ev: Cross posts it (adjust: Left / Right too). enabled (ui.button's): its
    text gray while it's off, and Cross does nothing then (off_selectable=True: only gray)."""
    h = h or (pt(58) if sub else pt(44)); x = pt(15)
    k = [rect('RECT_Cell', color=CELL, lp=FILL())]
    if focus: k.append(rect('RECT_Hilite', color=HILITE, lp=FILL(), binding=focus_binding()))
    def txt(name, color, binding=None):   # the row's text (enabled=: a gray copy shown while it's off)
        if sub: return label(name, text_, 'WIDGET_SUBHEADER_TEXT', LP(ha='HALIGN_LEFT', m=(x, pt(8), pt(30), 0)), color=color, size=pt(17), ellipsis=True, fit=True, binding=binding)
        return label(name, text_, 'WIDGET_SUBHEADER_TEXT', LP(ha='HALIGN_LEFT', va='VALIGN_CENTER', m=(x, 0, pt(30), 0)), color=color, size=pt(17), binding=binding)
    if enabled is None: k.append(txt('TXT_Cell', text_color or INK))
    else: k += [txt('TXT_Cell', text_color or INK, shown_if(enabled)), txt('TXT_CellOff', GRAY, shown_if(enabled, off=True))]
    if sub: k.append(label('TXT_Sub', sub, 'WIDGET_SUBHEADER_TEXT', LP(ha='HALIGN_LEFT', va='VALIGN_BOTTOM', m=(x, 0, pt(30), pt(8))), color=GRAY, size=pt(12), ellipsis=True, fit=True))
    if value or value_binding:
        k.append(label('TXT_Value', value or ' ', 'WIDGET_SUBHEADER_TEXT', LP(ha='HALIGN_RIGHT', va='VALIGN_CENTER', m=(0, 0, pt(15), 0)), color=GRAY, size=pt(17),
                       halign='RIGHT', binding=value_binding))
    if sep: k.append(hair('RECT_Sep', LP(h=3, va='VALIGN_BOTTOM', m=(x, 0, 0, 0))))
    beh = [focusable(), selectable(event(ev or 'LOOK_NOP'))] + ([adjustable(ev)] if adjust and ev else []) if focus else []
    return panel(name, k, LP(h=h), beh, binding=enabled_if(enabled) if enabled is not None and focus and not off_selectable else None)
def group(name, rows):
    """A grouped section: hairline, rows (build the last with sep=False), hairline; Up / Down step through it."""
    return stack('GRP_' + name, [hair('RECT_Top')] + rows + [hair('RECT_Bottom')], LP(), padding=0, behaviors=[nav(None)])

SDK_URL = 'https://github.com/hadobedo/FruitBasket'
def made_with(name='BTN_MadeWith', text_='Made with FruitBasket SDK', url=SDK_URL, color=None, hilite=None, size=None, lp=None, binding=None, stack_name='STACK_MadeWith'):
    """A centred, underlined link line (Cross: the browser), for the bottom of an app's main page. In a navigable of its
    own: a lone focusable between navigable groups is skipped."""
    from .ui import link
    from .app import text_w
    c, size = color or LINK, size or pt(15); w = int(text_w(text_, size)) + 8; h = pt(44)
    k = [rect('RECT_Hilite', color=hilite or HILITE, lp=FILL(), binding=focus_binding()),
         label('TXT_MadeWith', text_, 'WIDGET_SUBHEADER_TEXT', LP(w, ha='HALIGN_CENTER', va='VALIGN_CENTER'), color=c, size=size, halign='CENTER'),
         rect('RECT_Underline', color=c, lp=LP(w - 8, 3, ha='HALIGN_CENTER', va='VALIGN_CENTER', m=(0, int(size * 1.25), 0, 0)))]
    btn = panel(name, k, LP(h=h, m=(0, pt(18), 0, pt(18))), [focusable(), selectable(link(url))])
    return stack(stack_name, [btn], lp or LP(), padding=0, behaviors=[nav(None)], binding=binding)

def about(app):
    """The About page in this look: the app's icon, name and "by" line, its links as a grouped table (Cross: the
    browser), text sections (about=dict(sections=...)), and its note (App(about=dict(note=...))) as a made_with() link. phonekit's App uses it for every app."""
    a = app.about; x = pt(15); rows = []
    if app.icon_texture:
        rows.append(image('IMG_AboutIcon', app.icon_texture, LP(pt(76), pt(76), ha='HALIGN_CENTER', m=(0, pt(26), 0, 0))))
    rows.append(label('TXT_AboutName', app.name, 'WIDGET_HEADER_TEXT', LP(ha='HALIGN_CENTER', m=(0, pt(12), 0, 0)), color=INK, size=pt(22)))
    if a.get('by'): rows.append(label('TXT_AboutBy', a['by'], 'WIDGET_SUBHEADER_TEXT', LP(ha='HALIGN_CENTER', m=(0, pt(4), 0, 0)), color=GRAY, size=pt(15)))
    links = a.get('links', [])
    if links:
        cells = []
        for i, l in enumerate(links):   # (label, handle[, url])
            k, v = l[0], l[1]; last = i == len(links) - 1; url = l[2] if len(l) > 2 else None
            lg = app.logo_image('IMG_LinkLogo', k, pt(20), x, LINK); tx = x + (pt(32) if lg else 0)
            kids = [rect('RECT_Cell', color=CELL, lp=FILL())] + ([rect('RECT_Hilite', color=HILITE, lp=FILL(), binding=focus_binding())] if url else []) \
                + ([lg] if lg else []) + [
                label('TXT_LinkKey', k, 'WIDGET_SUBHEADER_TEXT', LP(ha='HALIGN_LEFT', va='VALIGN_CENTER', m=(tx, 0, 0, 0)), color=INK, size=pt(17)),
                label('TXT_LinkValue', v, 'WIDGET_SUBHEADER_TEXT', LP(ha='HALIGN_RIGHT', va='VALIGN_CENTER', m=(0, 0, pt(32) if url else x, 0)), color=GRAY, size=pt(17))]
            if url: kids.append(label('TXT_Chevron', '>', 'WIDGET_SUBHEADER_TEXT', LP(ha='HALIGN_RIGHT', va='VALIGN_CENTER', m=(0, 0, x, 0)), color=HAIR, size=pt(17)))
            if not last: kids.append(hair('RECT_Sep', LP(h=3, va='VALIGN_BOTTOM', m=(tx, 0, 0, 0))))
            cells.append(panel('PAN_Link%d' % i, kids, LP(h=pt(44)), [focusable(), selectable(ui.link(url))] if url else None))
        rows += [section('TXT_LinksTitle', 'Links'), group('Links', cells)]
    for j, (hdr, lines) in enumerate(a.get('sections', [])):   # about=dict(sections=[(header, [line, ...])]): plain text rows
        cells = [panel('PAN_Sec%d_%d' % (j, i), [rect('RECT_Cell', color=CELL, lp=FILL()),
                 label('TXT_SecLine', t, 'WIDGET_SUBHEADER_TEXT', LP(ha='HALIGN_LEFT', va='VALIGN_CENTER', m=(x, 0, x, 0)), color=INK, size=pt(15))]
                 + ([] if i == len(lines) - 1 else [hair('RECT_Sep', LP(h=3, va='VALIGN_BOTTOM', m=(x, 0, 0, 0)))]), LP(h=pt(34))) for i, t in enumerate(lines)]
        rows += [section('TXT_SecTitle%d' % j, hdr), group('Sec%d' % j, cells)]
    if a.get('note'): rows.append(made_with(text_=a['note']))
    return stack('STACK_About', rows, LP(), padding=0)
