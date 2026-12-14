"""Run the SDK audio client and audiod over loopback with a buffer output."""
from pathlib import Path
import os
import subprocess

root = Path(__file__).resolve().parents[1]
runtime = root / 'sdk/runtime'
out = root / 'tests/build'
out.mkdir(exist_ok=True)
source = (runtime / 'client.c').read_text()
(out / 'audio_client.inc').write_text(source[source.index('// ---- audio:'):source.index('static void tx(')])
host = (runtime / 'host.c').read_text()
(out / 'audio_host.inc').write_text(host[host.index('static void audio_tick('):host.index('// FruitBasket updated from inside')])
exe = out / 'audio_test'
subprocess.run([os.environ.get('CC', 'clang'), '-std=gnu11', '-Wall', '-Wextra', '-Werror',
                f'-DFB_ROOT="{out}"', f'-DAUDIO_DIR="{out}"', '-I', str(runtime), '-I', str(out), str(root / 'tests/audio_test.c'), '-o', str(exe)], check=True)
subprocess.run([str(exe)], check=True)

exe = out / 'beeptest_test'
subprocess.run([os.environ.get('CC', 'clang'), '-std=gnu11', '-Wall', '-Wextra', '-Werror',
                '-I', str(runtime), str(root / 'tests/beeptest_test.c'), '-lm', '-o', str(exe)], check=True)
subprocess.run([str(exe)], check=True)
