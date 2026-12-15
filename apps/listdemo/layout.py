#!/usr/bin/env python3
"""List Demo: a list the app fills from C (ui.list_view, FruitBasket 0.2.9). Not served (Makefile NOT_SERVED): it's the
console test for lists. Values (set by app.c): TEXT(0) whether lists are on, TEXT(1) the last row pressed / focused."""
import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '../../sdk/layout'))
from phonekit import App
from phonekit.ui import *

app = App(name='List Demo', slug='listdemo', glyph='APP_ICON_CONTACTS_SMALL', version='0.1',
          description='A test list for FruitBasket lists')
ICONS = ['audio_play', 'APP_ICON_PHONE_SMALL', 'APP_ICON_MAP_SMALL', 'APP_ICON_CAMERA_SMALL']   # icon 1..4 in app.c

@app.screen
def screen():
    return stack('STACK_Demo', [
        label('TXT_DemoState', ' ', 'WIDGET_SUBHEADER_TEXT', LP(ha='HALIGN_CENTER', m=(0, 8, 0, 0)), size=34, binding=bind_text(TEXT(0))),
        label('TXT_DemoLast', ' ', 'WIDGET_SUBHEADER_TEXT', LP(ha='HALIGN_CENTER'), size=30, color='COLOR_TEXT_LIGHT_EMPHASIS_LOW', binding=bind_text(TEXT(1))),
        stack('STACK_DemoButtons', [button('LISTDEMO_FEWER', 'Fewer', 220, 96, size=36), button('LISTDEMO_MORE', 'More', 220, 96, size=36),
                                    button('LISTDEMO_TOP', 'To row 1', 260, 96, size=36)],
              LP(ha='HALIGN_CENTER'), horizontal=True, behaviors=[row_nav()]),
        list_view('LIST_Demo', rows=24, icons=ICONS, value='number', empty='No rows - press More'),
    ])

if __name__ == '__main__':
    app.main()
