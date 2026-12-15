"""Run the assembled pad update and real foreground feed on a fake pad and CTL."""
from pathlib import Path
import subprocess
import tempfile

with tempfile.TemporaryDirectory() as temp:
    out = Path(temp)
    binary = out / 'options.bin'
    subprocess.run(['nasm', '-f', 'bin', 'sdk/runtime/options.asm', '-o', binary], check=True)
    code = binary.read_bytes()
    assert code[:13] == bytes.fromhex('81 e1 00 01 00 00 0f b7 c0 09 c8 09 d0')
    assert code[-8:] == bytes.fromhex('89 43 30 e9') + bytes(4)
    assert bytes.fromhex('48 b9 d0 e6 73 80 00 00 00 00') in code   # the CTL address: a movabs (execute-only code space)
    # The return jump as options_attach relocates it (here: to the next instruction). Map pad 0 at the game's VA.
    wrapper = out / 'pad.asm'
    wrapper.write_text(f'''
bits 64
global update
section .text
update:
    push rbx
    mov rbx, rdi
    mov eax, esi
    incbin "{binary}", 0, {len(code)-4}
    dd 0
    setz al
    movzx eax, al
    pop rbx
    ret
section .note.GNU-stack noalloc noexec nowrite progbits
''')
    obj = out / 'pad.o'
    subprocess.run(['nasm', '-f', 'elf64', wrapper, '-o', obj], check=True)
    test = out / 'pad'
    subprocess.run(['cc', '-Wall', '-Wextra', '-Werror', '-no-pie', '-Isdk/runtime',
                    '-Wl,--section-start=.pad=0xe463630', 'tests/foreground_pad_test.c', obj, '-o', test], check=True)
    subprocess.run([test], check=True)
