#!/usr/bin/env python3
"""Frame Gen: ps5-mvfg's in-game menu (L1 + R1 + touchpad) mirrored on the phone, in FruitBasket's look
(phonekit.look; FruitBasket app, see docs/apps.md). Nothing about MVFG's rows is in this app: MVFG writes its menu (pages, rows, values,
what's greyed, banners) to /data/ps5-fg/menu/model.txt and takes the phone's Left / Right from /data/ps5-fg/menu/cmd
(app.c), so a row MVFG adds shows here as it does in its menu.

Every page is the same screen: MAXROWS focusable rows over two multi-line texts, the row names (TEXT(2)) and their
values (TEXT(3)), one row a two-line step (ROW_H), so the texts stay on their rows.
INT(1) = the page's row count (rows past it are hidden). (INT(2), MVFG's menu style: the in-game menu's; the phone
keeps FruitBasket's look.)
TEXT(0): the live line (real / total fps, temperatures, power); TEXT(1): the banner or a note."""
import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '../../sdk/layout'))
from phonekit import App, look
from phonekit.look import pt
from phonekit.ui import *
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
from author import ABOUT, AUTHOR

MAXROWS = 9                    # rows on a page, at most (MVFG's MD_MAX_ITEMS; app.c MAXROWS)
PT, LINE = 38, 51              # list text: a line of game text is 51 units at 38 pt (docs/apps.md, Lists)
ROW_H = 2 * LINE               # a row = two lines: its text, then a blank one (the texts drift off rows of any other height)
COUNT = INT(1)
# MVFG's pages (its main page, Tuning, Game patches, Upscaling: app.c MV_PAGE); its sub-page rows are these tabs
TABS = [('Frame Gen', 'sparkle'), ('Tuning', 'sliders'), ('Patches', 'patch'), ('Upscaling', 'expand')]
W = 864

# The icon: our own sparkle (icon.png), or MVFG_ICON = another file.
ICON = os.environ.get('MVFG_ICON') or os.path.join(os.path.dirname(os.path.abspath(__file__)), 'icon.png')
# credits: two lines, ps5-mvfg's author first (Sword_PDF), then FruitBasket's; no SDK link in this app
CREDITS2 = [['PS5-MVFG by', ('x', '@Sword_PDF')], ['FruitBasket by', ('x', '@Nicks_Works'), ('github', 'hadobedo')]]
# MVFG_MAIN=1 (apps/mvfg_main): the same app for ps5-mvfg's main builds (Sword_PDF's), with its own payload package
MAIN = os.environ.get('MVFG_MAIN') == '1'
app = App(author=AUTHOR, name='ps5-mvfg' if MAIN else 'ps5-mvfg (fork)', slug='mvfg_main' if MAIN else 'mvfg', glyph='APP_ICON_CAMERA_SMALL', icon=ICON, about=dict(ABOUT, note=''), credits=CREDITS2, version='0.1', changes='First release',
          requires=[('ps5-mvfg', 'github.com/mastersword64/ps5-mvfg' if MAIN else 'github.com/hadobedo/ps5-mvfg')], depends=['ps5_mvfg_main' if MAIN else 'ps5_mvfg'],
          description="ps5-mvfg's frame generation menu on the phone", **look.app_args(len(TABS)))
look.use(app, {i: t for i, (t, _) in enumerate(TABS)}, TABS)


def row(i):
    """Row i: a grouped-table cell, gray while focused; Left / Right / Cross post MV_ROW<i> (app.c steps MVFG's row).
    Shown while the page has more than i rows. The same on every page (one copy: its texts come from app.c)."""
    ev = event('MV_ROW%d' % i)
    k = [rect('RECT_Cell', color=look.CELL, lp=FILL()), rect('RECT_Hilite', color=look.HILITE, lp=FILL(), binding=focus_binding()),
         look.hair('RECT_Sep', LP(h=3, va='VALIGN_BOTTOM', m=(pt(15), 0, 0, 0)))]
    return panel('BTN_Row_%d' % i, k, LP(W, ROW_H), [focusable(), selectable(ev), adjustable(ev)], binding=bind_if('Visible', COUNT, i, op='GREATER'))

def rows():
    col = stack('STACK_Rows', [row(i) for i in range(MAXROWS)], LP(W, va='VALIGN_TOP'), padding=0, behaviors=[nav(None)])
    top = (ROW_H - LINE) // 2
    names = label('TXT_Names', ' ', 'WIDGET_SUBHEADER_TEXT', LP(W - 400, ha='HALIGN_LEFT', va='VALIGN_TOP', m=(pt(15), top, 0, 0)),
                  color=look.INK, size=PT, halign='LEFT', binding=bind_text(TEXT(2)))
    vals = label('TXT_Vals', ' ', 'WIDGET_SUBHEADER_TEXT', LP(420, ha='HALIGN_RIGHT', va='VALIGN_TOP', m=(0, top, pt(15), 0)),
                 color=look.LINK, size=PT, halign='RIGHT', binding=bind_text(TEXT(3)))
    return panel('PAN_List', [look.hair('RECT_Top'), col, names, vals], LP(W, ROW_H * MAXROWS, ha='HALIGN_CENTER'))

def menu(main=False):
    """Every page: the live line and the banner, then the rows (the same on all four: app.c fills them per page)."""
    live = label('TXT_Live', ' ', 'WIDGET_SUBHEADER_TEXT', LP(W - 2 * pt(15), ha='HALIGN_LEFT', m=(pt(15), pt(14), 0, 0)), color=look.INK, size=pt(13),
                 binding=bind_text(TEXT(0)), wrap=True, rich=True)   # (a line each: fps, CPU, GPU, fan, power, as the overlay)
    msg = label('TXT_Msg', ' ', 'WIDGET_SUBHEADER_TEXT', LP(W - 2 * pt(15), ha='HALIGN_LEFT', m=(pt(15), pt(4), 0, pt(10))), color=look.LINK, size=pt(12),
                binding=bind_text(TEXT(1)))
    return stack('STACK_Menu', [live, msg, rows()], LP(W), padding=0)   # (no SDK link here: the credits name both projects)

@app.screen
def main_page():
    return menu(main=True)

@app.page(1)
def tuning():
    return menu()

@app.page(2)
def patches():
    return menu()

@app.page(3)
def upscaling():
    return menu()

if __name__ == '__main__':
    app.main()
