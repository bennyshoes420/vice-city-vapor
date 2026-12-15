#!/usr/bin/env python3
"""Toast Test: posts the game's own toast and help text (phone_toast / phone_help_text, FruitBasket 0.2.9). Not served
(Makefile NOT_SERVED): it's the console test for game toasts. TEXT(0): whether phoned shows them, TEXT(1): the last result."""
import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '../../sdk/layout'))
from phonekit import App
from phonekit.ui import *

app = App(name='Toast Test', slug='toasttest', glyph='APP_ICON_AI_ASSISTANT_SMALL', game='01.002.001', version='0.1',
          description='Shows a game toast and help text (test)')

@app.screen
def screen():
    return stack('STACK_TT', [
        label('TXT_TTHead', 'Game toasts', 'WIDGET_HEADER_TEXT', LP(ha='HALIGN_CENTER'), size=56),
        label('TXT_TTState', ' ', 'WIDGET_SUBHEADER_TEXT', LP(ha='HALIGN_CENTER', m=(0, 8, 0, 0)), size=34, binding=bind_text(TEXT(0))),
        label('TXT_TTLast', ' ', 'WIDGET_SUBHEADER_TEXT', LP(ha='HALIGN_CENTER'), size=30, color='COLOR_TEXT_LIGHT_EMPHASIS_LOW', binding=bind_text(TEXT(1))),
        stack('STACK_TTButtons', [button('TOASTTEST_TOAST', 'Toast', 260, 96, size=36), button('TOASTTEST_HELP', 'Help text', 260, 96, size=36)],
              LP(ha='HALIGN_CENTER', m=(0, 24, 0, 0)), horizontal=True, behaviors=[row_nav()]),
    ])

if __name__ == '__main__':
    app.main()
