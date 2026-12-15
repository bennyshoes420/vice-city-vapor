"""Local speaker test. Never publish to the store."""
import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '../../sdk/layout'))
from phonekit import App, look
from phonekit.ui import LP, TEXT, bind_text, stack

app = App(name='Beep Test', slug='beeptest', glyph='audio_play', version='0.1',
          description='Local speaker test', **look.app_args())
look.use(app, {0: 'Beep Test'})

@app.screen
def screen():
    return stack('STACK_Test', [look.group('Output', [
        look.cell('ROW_Sound', 'Playing', value_binding=bind_text(TEXT(0)), focus=False, sep=False)])], LP())

if __name__ == '__main__':
    app.main()
