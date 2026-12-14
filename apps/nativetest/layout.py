# Native Test - console checks for phone_native / phone_sym (not served: Makefile NOT_SERVED). See app.c.
import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '../../sdk/layout'))
from phonekit import App
from phonekit.ui import *

app = App(name='Native Test', slug='nativetest', glyph='APP_ICON_AI_ASSISTANT_SMALL', game='01.002.001', version='0.1')

@app.screen
def screen():
    return stack('STACK_NT', [
        label('TXT_NTHead', 'Native calls', 'WIDGET_HEADER_TEXT', LP(ha='HALIGN_CENTER'), size=56),
        label('TXT_NTStatus', ' ', binding=bind_text(TEXT(0)), rich=True),
    ])

if __name__ == '__main__':
    app.main()
