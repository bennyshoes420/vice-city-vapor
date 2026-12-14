#!/usr/bin/env python3
"""Keyboard Test: opens the PS5 keyboard from inside the game (FruitBasket 0.2.9 test, not served). TEXT(0): state."""
import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '../../sdk/layout'))
from phonekit import App
from phonekit.ui import *

app = App(name='Keyboard Test', slug='imetest', glyph='APP_ICON_AI_ASSISTANT_SMALL', game='01.002.001', version='0.1',
          description='Opens the PS5 keyboard over the game (test)')

@app.screen
def screen():
    return stack('STACK_IT', [
        label('TXT_ITHead', 'Keyboard test', 'WIDGET_HEADER_TEXT', LP(ha='HALIGN_CENTER'), size=56),
        label('TXT_ITState', ' ', 'WIDGET_SUBHEADER_TEXT', LP(ha='HALIGN_CENTER', m=(0, 8, 0, 0)), size=34, binding=bind_text(TEXT(0))),
        button('IMETEST_OPEN', 'Open keyboard', 400, 96, size=36),
    ])

if __name__ == '__main__':
    app.main()
