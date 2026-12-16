#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 bennyshoes420 (Vice City Vapor: https://github.com/bennyshoes420/vice-city-vapor)
"""Puffco: control a Puffco Peak Pro from GTA VI's phone (FruitBasket app), laid out like the Puffco app.
Tabs: Home, Profiles, Lighting, Metrics; and a Color page (a profile's or the lantern's colour, from a row).

Home is a live page (Makefile: PHONE_LIVE_PAGE=0): its picture (PIC_DIAL, slot 0) is what dial.c draws, up to 30
frames a second: the Peak Pro lit in the profile's colour while it's idle, the heat screen while it heats. dial.png is
what it shows until the first frame. The labels sit on top so the numbers stay sharp.

The 10 texts and 7 ints are few, so a page that isn't on screen lends its values to the one that is: app.c writes
each page's own when it comes up (PHONE_EV_PAGE). Always: TEXT(2) the Puffco's name, TEXT(3) the status line (the
card's), INT(1) 100 (meters' max), INT(2) 1 while connected (Home, Profiles), INT(6) 1 while connected (Lighting,
Color: a value may have at most 32 bindings), INT(5) the selected profile + 1 (0: none) for Home's colour dot.
  Profiles INT(0) 1 while lists are off (the host has none): TEXT(0) TEXT(1) TEXT(4) TEXT(5) the plain rows
  Home     TEXT(0) big middle "412°" / "DONE"  TEXT(9) under it "0:42 LEFT"  TEXT(5) the pill "READY TO RIP"
           TEXT(8) the profile card "NEW PROFILE~n~562° | 1:09 | Extreme"  TEXT(6) battery "95%"  TEXT(1) "15-20 dabs"
           TEXT(7) bowl "70°"  TEXT(4) total dabs   INT(0) battery %   INT(4) bowl heat 0..100 (<= 8: safe to touch)
  Lighting TEXT(6) lantern colour  TEXT(7) its animation  TEXT(1) brightness "80%"  INT(0) bit 0 lantern on, bit 1 stealth
  Metrics  TEXT(0) total dabs  TEXT(9) "7.2"  TEXT(6) today  TEXT(7) streak  TEXT(1) best streak; the chart: PIC_WHEEL0..1
  Color    TEXT(1) the name in caps  TEXT(6) hue "280°"  TEXT(5) brightness "100%"; the wheel: PIC_WHEEL0..3
"""
import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '../../sdk/layout'))
from phonekit import App, look
from phonekit.look import pt
from phonekit.ui import *
from PIL import Image, ImageDraw
HERE = os.path.dirname(os.path.abspath(__file__))

TABS = {0: 'Home', 1: 'Profiles', 2: 'Lighting', 3: 'Metrics'}
TAB_ICONS = [('Home', 'home'), ('Profiles', 'sparkle'), ('Lighting', 'bulb'), ('Metrics', 'chart')]
ON, ON_LIGHTS = (INT(2), 1), (INT(6), 1)
OFF = (INT(2), 0)
GREEN = 'COLOR_VALUE_POSITIVE'

_icon = look.icon
def icon(kind):
    """look's tab icons, and two of the Puffco app's: a bulb (Lighting) and bars (Metrics)."""
    if kind not in ('bulb', 'chart'): return _icon(kind)
    S = 512; im = Image.new('RGBA', (S, S), (0, 0, 0, 0)); d = ImageDraw.Draw(im); w = (255, 255, 255, 255); L = 34
    if kind == 'bulb':
        d.ellipse((126, 52, 386, 312), outline=w, width=L)
        d.rectangle((190, 290, 322, 330), fill=(0, 0, 0, 0))
        d.line([(196, 286), (196, 372)], fill=w, width=L); d.line([(316, 286), (316, 372)], fill=w, width=L)
        d.line([(180, 372), (332, 372)], fill=w, width=L); d.line([(200, 430), (312, 430)], fill=w, width=L)
    else:
        for i, h in enumerate((170, 300, 230, 380)):
            x = 88 + i * 92; d.rounded_rectangle((x, 450 - h, x + 60, 450), 14, fill=w)
    return im
look.icon = icon

import datetime
VERSION = '1.0.3'
BUILT = datetime.datetime.now(datetime.timezone.utc).strftime('%Y-%m-%d %H:%M UTC')   # About shows it: which build is loaded
import os, sys
if len(sys.argv) > 1:                                    # the build dir: the same time for app.c's logs and the AIO popups
    os.makedirs(sys.argv[1], exist_ok=True)
    open(os.path.join(sys.argv[1], 'built.txt'), 'w').write(BUILT)
    open(os.path.join(sys.argv[1], 'vcv_built.h'), 'w').write('#define VCV_VERSION "%s"\n#define VCV_BUILT "%s"\n' % (VERSION, BUILT))
app = App(name='Vice City Vapor', slug='puffco', glyph='APP_ICON_AI_ASSISTANT_SMALL', version=VERSION,
          icon=os.path.join(os.path.dirname(os.path.abspath(__file__)), 'icon.png'), author='bennyshoes420',
          description="Control a Puffco Peak Pro over the PS5's own Bluetooth",
          about=dict(by='bennyshoes420', links=[], sections=[('Version', ['Vice City Vapor %s (Puffco app)' % VERSION, 'Built %s' % BUILT])], note='Bluetooth: PS5 controller 0, Lorax protocol. Made with FruitBasket SDK'),
          parents={'color': UP}, **look.app_args(tabs=len(TABS)))
look.use(app, dict(TABS, color='Color', devices='Paired Puffcos'), TAB_ICONS)
# No About button in the nav bar: Up from the top of a page landed on it instead of scrolling back up (PS5 test,
# 2026-12-16). About is a row at the bottom of Home instead; its page keeps the nav bar's Back.
_TITLES = dict(TABS, color='Color', devices='Paired Puffcos')
def nav_items():                       # look.use's nav bar without its About button
    n = app.current_page
    out = [label('TXT_Title', _TITLES.get(n, app.about_label if n == ABOUT else app.name), 'WIDGET_HEADER_TEXT', CENTER(), color=look.INK, size=44)]
    if n in (ABOUT, 'devices'): out.append(look.bar_button(app, 'Back', 'Back', [focusable(), selectable(UP)], chevron=True))
    return out
app.header_items = nav_items
# The live page's picture must be the first one (slot 0); 256 x 256, stretched to HERO x HERO.
TEX_DIAL = app.picture(Image.open(os.path.join(HERE, 'dial.png')).convert('RGBA'), 256, slot='dial')
HERO = 600
# A dot in each profile's colour (app.c paints them: PIC_DOT0..3), the list's icons 1..4
def dot_png():
    from PIL import ImageDraw
    im = Image.new('RGBA', (512, 512), (0, 0, 0, 0)); ImageDraw.Draw(im).ellipse((80, 80, 432, 432), fill=(120, 120, 128, 255))
    return im.resize((128, 128), Image.LANCZOS)
TEX_DOTS = [app.picture(dot_png(), 128, slot='dot%d' % i) for i in range(4)]
# The colour page's wheel (app.c paints it with dial_wheel: PIC_WHEEL0..3); Metrics borrows 0..1 for its chart
def wheel_png():
    import colorsys, math
    n = 256; im = Image.new('RGBA', (n, n), (0, 0, 0, 255)); px = im.load(); c = n / 2
    for y in range(n):
        for x in range(n):
            dx, dy = x + .5 - c, y + .5 - c; r = math.hypot(dx, dy)
            if r <= 110:
                h = (math.degrees(math.atan2(-dx, dy)) % 360) / 360
                px[x, y] = tuple(int(v * 255 + .5) for v in colorsys.hsv_to_rgb(h, r / 110, 1)) + (255,)
    return im
# 256 x 256 in four 128 x 128 quarters (PIC_WHEEL0..3: top left, top right, bottom left, bottom right): the one 256
# texture is the heat screen's, which only takes frames on its own page
_w = wheel_png()
TEX_WHEEL = [app.picture(_w.crop((128 * (i % 2), 128 * (i // 2), 128 * (i % 2) + 128, 128 * (i // 2) + 128)), 128, slot='wheel%d' % i)
             for i in range(4)]
WHEEL = 480


def info(name, title, binding, sep=True):
    return look.cell(name, title, value_binding=binding, focus=False, sep=sep)


def action(name, title, ev, enabled, color=None, sep=True, h=None):
    return look.cell(name, title, text_color=color or look.LINK, ev=ev, enabled=enabled, sep=sep, h=h)


M = pt(12)                     # the pages' side margin
CW = look.W - 2 * M            # a full-width card


def solo(name, item):
    """A focusable that sits alone between groups in its own nav(None) column: the game skips a lone focusable there
    (FruitBasket docs/pages.md), so Up never reached it and the page stayed scrolled down."""
    return stack('NAV_' + name, [item], LP(), padding=0, behaviors=[nav(None)])


def STOP():
    """A focus stop that does nothing on Cross: the D-pad steps through a page of tiles (the page scrolls with it), so Up
    reaches the top of the page before the nav bar's About."""
    return [focusable(), selectable(event('LOOK_NOP'))]


def card(name, kids, w, h, m=(0, 0, 0, 0), behaviors=None, binding=None):
    """A rounded card in the cell colour (the Puffco app's tiles); with behaviors it lights up while focused."""
    bg = [rect('RECT_%sBg' % name, color=look.CELL, radius=pt(10), lp=FILL())]
    if behaviors: bg.append(rect('RECT_%sHi' % name, color=look.HILITE, radius=pt(10), lp=FILL(), binding=focus_binding()))
    return panel(name, bg + kids, LP(w, h, ha='HALIGN_LEFT', m=m), behaviors, binding)


def txt(name, raw, size, x, y, color=look.INK, binding=None, w=None, style='WIDGET_SUBHEADER_TEXT', ha='HALIGN_LEFT'):
    return label(name, raw, style, LP(w=w, ha=ha, va='VALIGN_TOP', m=(x, y, 0, 0) if ha == 'HALIGN_LEFT' else (0, y, x, 0)),
                 color=color, size=size, binding=binding)


def section(name, title):
    return label(name, title, 'WIDGET_SUBHEADER_TEXT', LP(ha='HALIGN_LEFT', m=(M + pt(4), pt(14), 0, pt(6))), color=look.GRAY, size=pt(13))


@app.screen
def home():
    """As the Puffco app's Home: the Peak Pro (or the heat screen), its name, a pill with its state, the selected
    profile with Start, Battery and Bowl Temp, Total Device Dabs; then Boost / Stop and the connection."""
    def over(name, path, y, size, style='WIDGET_SUBHEADER_TEXT'):
        return label(name, ' ', style, LP(w=HERO - 120, ha='HALIGN_CENTER', m=(0, y, 0, 0)), color=look.INK, size=size,
                     halign='CENTER', binding=bind_text(path))
    hero = panel('PAN_Hero', [
        image('IMG_Dial', TEX_DIAL, LP(w=HERO, h=HERO, ha='HALIGN_CENTER'), fill=True),
        over('TXT_Big', TEXT(0), HERO // 2 - pt(40), pt(58), style='WIDGET_HEADER_TEXT'),
        over('TXT_Sub', TEXT(9), HERO // 2 + pt(26), pt(12))], LP(h=HERO),
        # focusable (Cross does nothing): the page opens here, not on Start, and Up from Start scrolls back to the top
        # before the nav bar's About
        STOP())
    name = label('TXT_Name', ' ', 'WIDGET_HEADER_TEXT', LP(w=look.W - 60, ha='HALIGN_CENTER'), color=look.INK,
                 size=pt(22), halign='CENTER', binding=bind_text(TEXT(2)))
    pw = pt(150)
    pill = panel('PAN_Pill', [rect('RECT_Pill', color=look.CELL, radius=pt(11), lp=FILL()),
                              rect('RECT_PillDot', color=GREEN, radius=pt(3), lp=LP(pt(6), pt(6), ha='HALIGN_LEFT', va='VALIGN_CENTER', m=(pt(10), 0, 0, 0)),
                                   binding=shown_if(ON)),
                              label('TXT_Pill', ' ', 'WIDGET_SUBHEADER_TEXT', LP(w=pw - pt(24), ha='HALIGN_RIGHT', va='VALIGN_CENTER', m=(0, 0, pt(6), 0)),
                                    color=look.INK, size=pt(10), halign='CENTER', binding=bind_text(TEXT(5)))],
                 LP(pw, pt(22), ha='HALIGN_CENTER', m=(0, pt(4), 0, pt(14))))
    # the selected profile: its colour (the dot of its slot, INT(5) = slot + 1), name and settings; Cross starts it
    ph = pt(64); d = pt(44)
    dots = [image('IMG_PDot%d' % i, TEX_DOTS[i], LP(d, d, ha='HALIGN_LEFT', va='VALIGN_CENTER', m=(pt(8), 0, 0, 0)),
                  binding=bind_alpha(INT(5), {i + 1: 100}, default=0)) for i in range(4)]
    start = panel('PAN_Start', [rect('RECT_StartBg', color='COLOR_GRAY_MID', radius=pt(13), lp=FILL()),
                                label('TXT_Start', 'START', 'WIDGET_HEADER_TEXT', CENTER(), color=look.INK, size=pt(12))],
                  LP(pt(70), pt(26), ha='HALIGN_RIGHT', va='VALIGN_CENTER', m=(0, 0, pt(12), 0)))
    prof = card('BTN_Start', dots + [
        label('TXT_Card', ' ', 'WIDGET_SUBHEADER_TEXT', LP(w=CW - pt(150), ha='HALIGN_LEFT', va='VALIGN_CENTER', m=(pt(64), 0, 0, 0)),
              color=look.INK, size=pt(14), binding=bind_text(TEXT(8))), start],
        CW, ph, m=(M, 0, 0, pt(10)), behaviors=[focusable(), selectable(event('PUFFCO_START'))], binding=enabled_if(ON))
    # Battery and Bowl Temp, side by side
    hw = (CW - pt(10)) // 2; th = pt(96); mw = hw - pt(28)
    batt = card('PAN_Batt', [txt('TXT_BattT', 'Battery', pt(13), pt(14), pt(10), look.GRAY),
                             txt('TXT_Batt', ' ', pt(26), pt(14), pt(28), binding=bind_text(TEXT(6)), style='WIDGET_HEADER_TEXT'),
                             meter('METER_Batt', mw, 8, color=GREEN, binding=bind_meter(INT(0), INT(1)),
                                   lp=LP(mw, 8, ha='HALIGN_LEFT', va='VALIGN_TOP', m=(pt(14), pt(62), 0, 0))),
                             txt('TXT_BattSub', ' ', pt(11), pt(14), pt(74), look.GRAY, binding=bind_text(TEXT(1)))], hw, th)
    bowl = card('PAN_Bowl', [txt('TXT_BowlT', 'Bowl Temp', pt(13), pt(14), pt(10), look.GRAY),
                             txt('TXT_Bowl', ' ', pt(26), pt(14), pt(28), binding=bind_text(TEXT(7)), style='WIDGET_HEADER_TEXT'),
                             meter('METER_Bowl', mw, 8, color=look.RED, binding=bind_meter(INT(4), INT(1)),
                                   lp=LP(mw, 8, ha='HALIGN_LEFT', va='VALIGN_TOP', m=(pt(14), pt(62), 0, 0))),
                             txt('TXT_Safe', 'Safe to touch', pt(11), pt(14), pt(74), look.GRAY, binding=shown_if((INT(4), 8, 'LESS_EQUAL'))),
                             txt('TXT_Hot', 'Hot', pt(11), pt(14), pt(74), look.RED, binding=shown_if((INT(4), 8, 'GREATER')))],
                hw, th, m=(pt(10), 0, 0, 0))
    tiles = stack('STACK_Tiles', [batt, bowl], LP(ha='HALIGN_LEFT', m=(M, 0, 0, pt(10))), horizontal=True, padding=0)
    dabs = card('PAN_Dabs', [txt('TXT_DabsT', 'Total Device Dabs', pt(13), pt(14), pt(10), look.GRAY),
                             txt('TXT_Dabs', ' ', pt(26), pt(14), pt(28), binding=bind_text(TEXT(4)), style='WIDGET_HEADER_TEXT')],
                CW, pt(70), m=(M, 0, 0, pt(6)))
    h = pt(42)
    heat = look.group('Heat', [action('ROW_Boost', 'Boost', 'PUFFCO_BOOST', ON, h=h),
                               action('ROW_Stop', 'Stop heating', 'PUFFCO_STOP', ON, color=look.RED, sep=False, h=h)])
    # the status line on its own (a long one, "No Puffco among 22 devices...", ran over a "Status" title)
    status = panel('ROW_Status', [rect('RECT_Cell', color=look.CELL, lp=FILL()),
                                  label('TXT_Status', ' ', 'WIDGET_SUBHEADER_TEXT', LP(ha='HALIGN_LEFT', va='VALIGN_CENTER', m=(pt(15), 0, pt(15), 0)),
                                        color=look.GRAY, size=pt(15), ellipsis=True, fit=True, binding=bind_text(TEXT(3))),
                                  look.hair('RECT_Sep', LP(h=3, va='VALIGN_BOTTOM', m=(pt(15), 0, 0, 0)))], LP(h=pt(44)))
    conn = look.group('Conn', [status,
                               action('ROW_Connect', 'Connect', 'PUFFCO_CONNECT', OFF, h=h),
                               action('ROW_Pair', 'Pair new Puffco (pairing mode)', 'PUFFCO_PAIR', None, h=h),
                               action('ROW_Disc', 'Disconnect', 'PUFFCO_DISCONNECT', ON, h=h),
                               look.cell('ROW_Devices', 'Paired Puffcos', value='\u203a', ev='PUFFCO_DEVICES', h=h),
                               action('ROW_Off', 'Power off the Puffco', 'PUFFCO_POWEROFF', ON, color=look.RED, sep=False, h=h)])
    about = look.group('About', [panel('ROW_About', [rect('RECT_Cell', color=look.CELL, lp=FILL()),
                                                     rect('RECT_Hilite', color=look.HILITE, lp=FILL(), binding=focus_binding()),
                                                     label('TXT_About', 'About Vice City Vapor ' + VERSION, 'WIDGET_SUBHEADER_TEXT',
                                                           LP(ha='HALIGN_LEFT', va='VALIGN_CENTER', m=(pt(15), 0, 0, 0)), color=look.LINK, size=pt(17))],
                                       LP(h=h), page_link(ABOUT, 0))])
    return stack('STACK_Home', [solo('Hero', hero), name, pill, solo('Start', prof), tiles, dabs, section('SEC_Heat', 'HEAT'), heat,
                                section('SEC_Conn', 'CONNECTION'), conn, panel('PAN_AboutGap', [], LP(h=pt(16))), about], LP(), padding=0)


PLAIN_TEXTS = (0, 1, 4, 5)   # Profiles' plain rows (lists off): page texts, not TEXT(2) / TEXT(3) (always the name and status)


@app.page(1)
def profiles():
    """The 4 profiles (Cross opens one), or one profile's editor (use it, name, temperature, time, vapor, colour, Save,
    Back): a list app.c fills."""
    # required=False: where the host has lists off (FruitBasket turns them off for a game session when it can't make its
    # row models), the app still opens; INT(0) = 1 then (on Profiles) and the plain rows below stand in (pick a profile, no editor)
    rows = list_view('LIST_Prof', rows=12, icons=TEX_DOTS, w=CW, row_h=pt(54), gap=pt(6), size=pt(17), sub_size=pt(13),
                     bg=look.CELL, focus_bg=look.HILITE, sub_color=look.GRAY, lp=LP(m=(0, pt(10), 0, pt(12))), required=False)
    plain = look.group('PPlain', [look.cell('ROW_PPlain%d' % i, 'Profile %d' % (i + 1), value_binding=bind_text(TEXT(PLAIN_TEXTS[i])),
                                            ev='PUFFCO_PROF%d' % i, enabled=ON_LIGHTS, sep=i < 3) for i in range(4)])
    note = label('TXT_PPlainNote', 'Cross uses a profile. Editing needs FruitBasket lists, which are off this game.',
                 'WIDGET_SUBHEADER_TEXT', LP(ha='HALIGN_LEFT', m=(M + pt(4), pt(6), M, 0)), color=look.GRAY, size=pt(12))
    fallback = stack('STACK_PPlain', [plain, note], LP(m=(0, pt(10), 0, pt(12))), padding=0, binding=bind_if('Visible', INT(0), 1))
    return stack('STACK_Profiles', [section('SEC_PList', 'MY DEVICE'), rows, fallback], LP(), padding=0)


@app.page(2)
def lighting():
    """The Peak Pro's lights: the lantern (on / off, its colour on the Color page, its animation), brightness and
    stealth mode."""
    h = pt(44)
    def sw(name, title, ev, bit):
        on = lambda: bind_alpha(INT(0), {v: 100 for v in range(4) if v & bit}, default=0)
        c = look.cell(name, title, ev=ev, enabled=ON_LIGHTS, h=h)
        return panel('PAN_' + name, [c, switch('SW_' + name, on, w=pt(46), h=pt(26), on_color=GREEN, lp=LP(pt(46), pt(26), ha='HALIGN_RIGHT', va='VALIGN_CENTER', m=(0, 0, pt(15), 0)))], LP(h=h))
    kw = dict(w=CW, h=h, vw=pt(110), size=pt(17), minus='\u2039', plus='\u203a', d=pt(28), bg=look.HILITE, key='COLOR_GRAY_MID', accent=look.LINK,
              lp=LP(CW, h, ha='HALIGN_CENTER'))
    lantern = look.group('Lantern', [
        sw('ROW_Lantern', 'Lantern', 'PUFFCO_LANTERN', 1),
        look.cell('ROW_LColor', 'Lantern color', value_binding=bind_text(TEXT(6)), ev='PUFFCO_LCOLOR', enabled=ON_LIGHTS, h=h, sep=False)])
    anim = stepper('LAnim', 'PUFFCO_LANIM', 'Animation', binding=bind_text(TEXT(7)), **kw)
    bright = stepper('LBri', 'PUFFCO_LBRI', 'Brightness', binding=bind_text(TEXT(1)), **kw)
    stealth = look.group('Stealth', [sw('ROW_Stealth', 'Stealth mode', 'PUFFCO_STEALTH', 2)])
    note = label('TXT_StealthNote', 'Stealth dims the lights while you heat.', 'WIDGET_SUBHEADER_TEXT', LP(ha='HALIGN_LEFT', m=(M + pt(4), pt(6), 0, 0)),
                 color=look.GRAY, size=pt(12))
    return stack('STACK_Lighting', [section('SEC_Lantern', 'LANTERN'), lantern, panel('PAN_LGap', [], LP(h=pt(8))), solo('LAnim', anim),
                                    section('SEC_Lights', 'LIGHTS'), solo('LBri', bright), panel('PAN_LGap2', [], LP(h=pt(8))), stealth, note], LP(), padding=0)


@app.page(3)
def metrics():
    """Total dabs, the Puffco's own average a day, a chart of the last 14 days (dabs a day, from the days the app saw
    the Puffco: PIC_WHEEL0..1 side by side, 256 x 128), today, the current and best streak."""
    q = CW // 2
    total = card('PAN_MTotal', [txt('TXT_MTotalT', 'Total Device Dabs', pt(13), pt(14), pt(10), look.GRAY),
                                txt('TXT_MTotal', ' ', pt(30), pt(14), pt(28), binding=bind_text(TEXT(0)), style='WIDGET_HEADER_TEXT'),
                                txt('TXT_MAvgT', 'Avg a day', pt(11), pt(14), pt(10), look.GRAY, ha='HALIGN_RIGHT'),
                                txt('TXT_MAvg', ' ', pt(17), pt(14), pt(28), binding=bind_text(TEXT(9)), ha='HALIGN_RIGHT')],
                 CW, pt(70), m=(M, pt(10), 0, pt(10)), behaviors=STOP())
    chart = panel('PAN_Chart', [image('IMG_Chart%d' % i, TEX_WHEEL[i], LP(w=q + 2, h=q + 2, ha='HALIGN_LEFT', va='VALIGN_TOP', m=(q * i - 1, -1, 0, 0)), fill=True)
                                for i in range(2)], LP(w=CW, h=q, ha='HALIGN_LEFT', m=(M, 0, 0, 0)), STOP())
    cap = label('TXT_MCap', 'Dabs a day, the last 14 days (today on the right)', 'WIDGET_SUBHEADER_TEXT', LP(ha='HALIGN_LEFT', m=(M + pt(4), pt(4), 0, pt(10))),
                color=look.GRAY, size=pt(11))
    hw = (CW - pt(10)) // 2; th = pt(84)
    def tile(name, title, path, m):
        return card('PAN_' + name, [txt('TXT_%sT' % name, title, pt(13), pt(14), pt(10), look.GRAY),
                                    txt('TXT_' + name, ' ', pt(24), pt(14), pt(30), binding=bind_text(path), style='WIDGET_HEADER_TEXT')], hw, th, m=m)
    row1 = stack('STACK_MRow1', [tile('MToday', 'Today', TEXT(6), (0, 0, 0, 0)), tile('MStreak', 'Current Streak', TEXT(7), (pt(10), 0, 0, 0))],
                 LP(ha='HALIGN_LEFT', m=(M, 0, 0, pt(10))), horizontal=True, padding=0)
    best = card('PAN_MBest', [txt('TXT_MBestT', 'Personal best streak', pt(13), pt(14), pt(10), look.GRAY),
                              txt('TXT_MBest', ' ', pt(24), pt(14), pt(30), binding=bind_text(TEXT(1)), style='WIDGET_HEADER_TEXT')], CW, th, m=(M, 0, 0, pt(8)), behaviors=STOP())
    note = label('TXT_MNote', 'Counted on this PS5 from the days the app sees your Puffco.', 'WIDGET_SUBHEADER_TEXT',
                 LP(ha='HALIGN_LEFT', m=(M + pt(4), pt(4), 0, 0)), color=look.GRAY, size=pt(11))
    return stack('STACK_Metrics', [solo('MTotal', total), solo('Chart', chart), cap, row1, solo('MBest', best), note], LP(), padding=0)


@app.page('color')
def color():
    """A colour, as the Puffco app's colour page: the profile's name, a colour wheel with a ring on the colour, then
    Hue, Brightness (D-pad Left / Right), Presets (White among them), Save and Cancel. app.c sets, while it's on screen:
    TEXT(1) the name in caps, TEXT(6) hue "280°", TEXT(5) brightness "100%" and the
    wheel's pictures (Circle = Cancel)."""
    rw = look.W - 2 * pt(12)
    name = label('TXT_CName', ' ', 'WIDGET_HEADER_TEXT', LP(w=look.W - 60, ha='HALIGN_CENTER', m=(0, pt(4), 0, pt(6))), color=look.INK,
                 size=pt(17), halign='CENTER', binding=bind_text(TEXT(1)))
    q = WHEEL // 2
    wheel = panel('PAN_Wheel', [image('IMG_Wheel%d' % i, TEX_WHEEL[i], LP(w=q + 2, h=q + 2, ha='HALIGN_LEFT', va='VALIGN_TOP',
                                                                          m=(q * (i % 2) - 1, q * (i // 2) - 1, 0, 0)), fill=True) for i in range(4)],
                  LP(w=WHEEL, h=WHEEL, ha='HALIGN_CENTER', m=(0, 0, 0, pt(8))))
    kw = dict(w=rw, h=pt(42), vw=pt(70), size=pt(16), minus='\u2039', plus='\u203a', d=pt(28), bg=look.HILITE, key=look.CELL, accent=look.LINK,
              lp=LP(rw, pt(42), ha='HALIGN_CENTER', m=(0, 0, 0, pt(2))))
    hue = stepper('CHue', 'PUFFCO_HUE', 'Hue', binding=bind_text(TEXT(6)), **kw)
    bri = stepper('CBri', 'PUFFCO_BRI', 'Brightness', binding=bind_text(TEXT(5)), **kw)
    pre = stepper('CPre', 'PUFFCO_PRESET', 'Presets', **kw)
    h = pt(40)
    acts = look.group('CActs', [action('ROW_CSave', 'Save', 'PUFFCO_COLOR_SAVE', ON_LIGHTS, h=h),
                                action('ROW_CCancel', 'Cancel', 'PUFFCO_COLOR_CANCEL', None, color=look.RED, sep=False, h=h)])
    return stack('STACK_Color', [name, wheel, solo('CHue', hue), solo('CBri', bri), solo('CPre', pre), acts], LP(), padding=0)


@app.page('devices')
def devices():
    """The Puffcos paired with this PS5 (opened from Home's Paired Puffcos row): Cross on one, twice, forgets it; Forget
    all. Forget removes only this PS5's pairing: nothing on the Puffco changes. app.c sets, while it's on screen: INT(0)
    how many there are, TEXT(0) (1) (4) (5) their names ("PEAK PRO  (connected)"); TEXT(3) the status / the ask."""
    h = pt(44)
    status = panel('ROW_DStatus', [rect('RECT_Cell', color=look.CELL, lp=FILL()),
                                   label('TXT_DStatus', ' ', 'WIDGET_SUBHEADER_TEXT', LP(ha='HALIGN_LEFT', va='VALIGN_CENTER', m=(pt(15), 0, pt(15), 0)),
                                         color=look.GRAY, size=pt(15), ellipsis=True, fit=True, binding=bind_text(TEXT(3)))], LP(h=h))
    def row(i):
        k = [rect('RECT_Cell', color=look.CELL, lp=FILL()), rect('RECT_Hilite', color=look.HILITE, lp=FILL(), binding=focus_binding()),
             label('TXT_Dev', ' ', 'WIDGET_SUBHEADER_TEXT', LP(ha='HALIGN_LEFT', va='VALIGN_CENTER', m=(pt(15), 0, pt(90), 0)),
                   color=look.INK, size=pt(17), ellipsis=True, fit=True, binding=bind_text(TEXT(PLAIN_TEXTS[i]))),
             label('TXT_DevForget', 'Forget', 'WIDGET_SUBHEADER_TEXT', LP(ha='HALIGN_RIGHT', va='VALIGN_CENTER', m=(0, 0, pt(15), 0)),
                   color=look.RED, size=pt(15))]
        if i: k.append(look.hair('RECT_Sep', LP(h=3, va='VALIGN_TOP', m=(pt(15), 0, 0, 0))))
        return panel('ROW_Dev%d' % i, k, LP(h=h), [focusable(), selectable(event('PUFFCO_DEV%d' % i))],
                     binding=bind_if('Visible', INT(0), i, 'GREATER'))
    rows = look.group('Devs', [row(i) for i in range(4)])
    none = label('TXT_DNone', 'No Puffco is paired with this PS5 yet.', 'WIDGET_SUBHEADER_TEXT',
                 LP(ha='HALIGN_LEFT', m=(M + pt(4), pt(6), M, 0)), color=look.GRAY, size=pt(15), binding=bind_if('Visible', INT(0), 0))
    all_ = look.group('DAll', [action('ROW_DAll', 'Forget all', 'PUFFCO_FORGET', None, color=look.RED, sep=False, h=h)])
    all_ = stack('STACK_DAll', [all_], LP(m=(0, pt(10), 0, 0)), padding=0, binding=bind_if('Visible', INT(0), 0, 'GREATER'))
    lines = ["Forget removes only this PS5's pairing.", 'Your Puffco keeps its profiles and settings.',
             'To use it again: pairing mode (button till it pulses blue),', 'then Home > Pair new Puffco.']
    note = stack('STACK_DNote', [label('TXT_DNote%d' % i, t, 'WIDGET_SUBHEADER_TEXT', LP(ha='HALIGN_LEFT', m=(M + pt(4), pt(8) if i == 0 else pt(2), M, 0)),
                                       color=look.GRAY, size=pt(12)) for i, t in enumerate(lines)], LP(), padding=0)
    # the rows last: a hidden row may keep its space (it does in the preview), so any gap is at the bottom
    return stack('STACK_Devices', [section('SEC_DStatus', 'STATUS'), status, all_, note, section('SEC_Devs', 'PAIRED WITH THIS PS5'), rows, none],
                 LP(), padding=0)


if __name__ == '__main__':
    app.main()
