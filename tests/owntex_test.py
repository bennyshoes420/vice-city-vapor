"""Exercise the home icon gallery queue, dictionary palette and legacy path offline."""
from pathlib import Path
from hashlib import sha256
import os, struct, subprocess, sys
from PIL import Image
import numpy as np

sys.path.insert(0, 'sdk/layout')
from phonekit import framework, game, picture, ui
from phonekit.app import App

out = Path('tests/build/owntex')
out.mkdir(parents=True, exist_ok=True)
framework.build(out)
legacy = dict((name, p.bytes()) for name, p, _ in framework.programs())
assert sha256(legacy['app_tile']).hexdigest() == '3614178583e4d208b6f288af4d71ee4a2155280dc0e116c1e1944cb52c2cdb17'
assert sha256(legacy['homescreen_main']).hexdigest() == '3e6e228b9689568ed465bba5c5d39f3ac262de30f1e901573e429a20ba6d1730'
assert len(set(framework.ICON_NAMES)) == 8
assert picture.key('fruitbasket_01') == 0x7095946c5cdea645
assert game.joaat('fruitbasket_01') == 0xba8f3c6b
for i, fragment in enumerate(framework.tile(owned=True).frags[1:]):
    _, tree = game.parse(fragment)
    img = game.named(tree, 'IMG_HomeIcon%d' % i)
    name = framework.ICON_NAMES[i]
    assert len(name.encode()) <= 14 and not game.kids(img, 'TiledTextureId')
    for field in ('TextureDictionary', 'Texture'):
        assert game.kid(img, field) == ui.V(field, name)
    assert game.kid(tree[0], 'BindingSet') == ui.bind_if('Visible', '_cellphoneAppId', framework.ICON_BASE + i)
assert i == 7

# No reserved slug, slot zero already used by the moving picture.
y, x = np.indices((256, 256))
pixels = np.zeros((256, 256, 4), dtype=np.uint8)
pixels[:, :, :3] = np.array([(255,0,0),(0,255,0),(0,0,255),(255,255,0)])[(y//128)*2+x//128]
pixels[:, :, 3] = 255
pixels[((x // 32) ^ (y // 32)) & 1 == 1, :3] //= 2
icon = str(out / 'test.png')
Image.fromarray(pixels).save(icon)
app = App('Fixture', 'fixture', 'audio_play', icon=icon, icon_corner=0)
assert app.picture(icon, 256, slot='field') == 'radio_mudclub'
@app.screen
def screen():
    return ui.image('IMG_Logo', app.icon_texture, ui.CENTER(256, 256))
app.build(str(out))
assert '#define PIC_FIELD 0' in (out / 'app_gen.h').read_text()
h = (out / 'pictures.h').read_text()
assert '#define APP_ICON_GLYPH 2' in h and '#define APP_NPICS 2' in h
assert '0x0000000000000000ull, 256, 256, 0x62, 65536, PIC1' in h

host = Path('sdk/runtime/host.c').read_text()
ot = Path('sdk/runtime/owntex.c').read_text()
def piece(s, start, end):
    return s[s.index(start):s.index(end, s.index(start))]
(out / 'gate_block.h').write_text(piece(host, 'static pid_t g_pid = -1;', 'static uint32_t rdw(uint64_t a)'))
(out / 'owntex_block.h').write_text(piece(ot, 'static intptr_t ot_proc;', '// 0x6af6d4d'))
(out / 'registration.h').write_text(piece(host, 'static int icon_registration(', 'static void icon_screen('))
(out / 'app.h').write_text(piece(host, 'struct app {', 'static int g_sock') +
                           piece(host, 'static uint32_t crc32c(', 'static int game_build_ok(') +
                           piece(host, '#define EDIT_WORK', 'static void edit_poll('))
flags = ['clang', '-std=c11', '-Wall', '-Wextra', '-Werror', '-O2', '-no-pie', '-Wl,-z,noexecstack',
         '-Isdk/runtime', '-I' + str(out)]
if os.getenv('SANITIZE'):
    flags += ['-fsanitize=address,undefined', '-g']
obj = out / 'owntex.o'
subprocess.run(['nasm', '-Werror', '-f', 'elf64', 'sdk/runtime/owntex.asm', '-o', obj], check=True)
for target, objects in [('owntex_gate_test', []), ('owntex_test', [obj])]:
    subprocess.run(flags + ['tests/' + target + '.c', *objects, '-o', out / target], check=True)
    subprocess.run([out / target], check=True)

for filename, fields in [('owned', ['TextureDictionary', 'Texture']), ('legacy', ['TiledTextureId'])]:
    _, tree = game.parse((out / filename).read_bytes())
    assert game.text(game.kid(tree[0], 'Name')).endswith('i0' if filename == 'legacy' else 'i1')
    img = game.named(tree, 'IMG_Logo')
    for field in ['TextureDictionary','Texture','TiledTextureId']:
        if field in fields:
            assert game.kid(img, field) == ui.V(field, 'radio_mudclub' if filename == 'legacy' else 'fruitbasket_01')
        else:
            assert not game.kids(img, field)
dds = (out / 'image.dds').read_bytes()
assert dds[:128] == struct.pack('<4s7I44xII4s20xI16x', b'DDS ',124,0x81007,256,256,65536,0,1,32,4,b'BC7 ',0x1000)
decoded = np.asarray(Image.frombytes('RGBA', (256, 256), dds[128:], 'bcn', (7, 'BC7')), dtype=int)
assert np.abs(decoded - pixels).max() <= 1
print('Home icon tile bindings, app logos, live slot 0 and all 65,536 DDS pixels passed')
