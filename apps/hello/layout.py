#!/usr/bin/env python3
"""Hello World: the smallest useful phone app (FruitBasket example, see docs/apps.md), in FruitBasket's look
(phonekit.look). Values (set by app.c): TEXT(0) uptime ("1:23"), TEXT(1) taps ("3 of 10"), INT(0) taps (0..10),
INT(1) 10, INT(2) 1 = goal reached."""
import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '../../sdk/layout'))
from phonekit import App, look
from phonekit.look import pt
from phonekit.ui import *
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
from author import ABOUT, AUTHOR, CREDITS

app = App(author=AUTHOR, name='Hello World', slug='hello', glyph='APP_ICON_AI_ASSISTANT_SMALL', about=ABOUT, credits=CREDITS, version='0.1',
          description='The smallest FruitBasket app: text, buttons and a bar', **look.app_args())
look.use(app, {0: 'Hello World'})

@app.screen
def screen():
    hello = label('TXT_Hello', 'Hello, world!', 'WIDGET_HEADER_TEXT', LP(ha='HALIGN_CENTER', m=(0, pt(24), 0, pt(4))), color=look.INK, size=pt(28))
    status = look.group('Status', [
        look.cell('ROW_Uptime', 'Running for', value_binding=bind_text(TEXT(0)), focus=False),
        look.cell('ROW_Taps', 'Taps', value_binding=bind_text(TEXT(1)), focus=False, sep=False)])
    bar = panel('PAN_Bar', [meter('METER_Taps', 864 - 2 * pt(15), 16, binding=bind_meter(INT(0), INT(1)))], LP(h=pt(24), m=(pt(15), pt(10), pt(15), 0)))
    actions = look.group('Actions', [
        look.cell('ROW_Tap', 'Tap me', text_color=look.LINK, ev='HELLO_TAP'),
        look.cell('ROW_Reset', 'Reset', text_color=look.RED, ev='HELLO_RESET', sep=False)])
    goal = label('TXT_Goal', 'Ten taps - nice!', 'WIDGET_SUBHEADER_TEXT', LP(ha='HALIGN_CENTER', m=(0, pt(18), 0, 0)), color=look.LINK, size=pt(17),
                 binding=bind_alpha(INT(2), {0: 0, 1: 100}))
    return stack('STACK_Hello', [hello, look.section('TXT_Status', 'Status'), status, bar, look.section('TXT_Actions', 'Actions'), actions, goal, look.made_with()], LP(), padding=0)

if __name__ == '__main__':
    app.main()
