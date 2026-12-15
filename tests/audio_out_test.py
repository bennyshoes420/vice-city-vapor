"""Exercise v7 and v8 clients on an ephemeral loopback port with a fake speaker."""
import os
from pathlib import Path
import socket
import struct
import subprocess

root = Path(__file__).resolve().parents[1]
out = root / 'tests/build'
out.mkdir(exist_ok=True)
exe = out / 'audio_out_test'
source = r'''
#include <assert.h>
#include <stdlib.h>
#include "spk_proto.h"
#undef SPK_PORT
#define SPK_PORT port
static int port;
#include "audio_out.c"
int main(int argc, char **argv) {
    port = atoi(argv[1]);
    if (argc == 3) return audio_out_open() == 0;
    assert(!audio_out_open());
    int16_t tv[2 * AUDIO_BLOCK] = {200, 400}, pad[AUDIO_BLOCK] = {0};
    assert(!audio_out_write(tv, pad));
    tv[0] = tv[1] = 0; pad[0] = -100;
    assert(!audio_out_write(tv, pad));
    tv[0] = -150; tv[1] = -52;
    assert(!audio_out_write(tv, pad));
    pad[0] = 500;
    assert(!audio_out_write(tv, pad));
    assert(audio_out_write(tv, pad));
}
'''
subprocess.run([os.environ.get('CC', 'clang'), '-std=gnu11', '-Wall', '-Wextra', '-Werror',
                '-I', str(root / 'sdk/runtime'), '-I', str(root / 'sdk/audiod'),
                '-x', 'c', '-', '-o', str(exe)], text=True, input=source, check=True)

def check(mode):
    with socket.create_server(('127.0.0.1', 0)) as server:
        server.settimeout(3)
        args = [exe, str(server.getsockname()[1])]
        if mode not in ('play', 'v8'):
            args.append(mode)
        with subprocess.Popen(args) as proc, server.accept()[0] as sock:
            sock.settimeout(3)
            route = 0
            blocks = []
            depth = 0
            while True:
                header = sock.recv(12, socket.MSG_WAITALL)
                if not header:
                    break
                magic, op, size = struct.unpack('<III', header)
                assert magic == 0x4B505346
                if op == 1:
                    assert size == 8
                    sock.sendall(struct.pack('<I', 6 if mode == 'old' else 8 if mode == 'v8' else 7))
                elif op == 2:
                    route = size
                elif op == 3:
                    pcm = sock.recv(size, socket.MSG_WAITALL)
                    assert len(pcm) == size
                    if size > 1024:
                        assert size == 4864 * 4 and not any(pcm)
                        depth = 4864
                    else:
                        assert size == 1024 and not any(pcm[4:])
                        blocks.append((route, *struct.unpack('<hh', pcm[:4])))
                elif op == 10:
                    assert mode == 'v8' and route == 3 and size == 1536
                    pcm = sock.recv(size, socket.MSG_WAITALL)
                    assert len(pcm) == size and not any(pcm[6:])
                    blocks.append(struct.unpack('<hhh', pcm[:6]))
                elif op == 8:
                    if len(blocks) == 5:
                        break  # disconnect during a query
                    sock.sendall(struct.pack('<I', depth))
                    if mode != 'stalled':
                        depth = 0
                else:
                    assert op == 4 and mode != 'old'
        assert proc.returncode == 0
        if mode == 'v8':
            assert blocks[:4] == [(200, 400, 0), (0, 0, -100), (-150, -52, -100), (-150, -52, 500)]
        elif mode == 'play':
            assert blocks[:4] == [(1, 200, 400), (2, -100, -100), (3, -150, -52), (1, -150, -52)]
        else:
            assert not blocks

for mode in ('old', 'stalled', 'play', 'v8'):
    check(mode)
print('v8 buses, v7 handshake, prebuffer, routes, stall and disconnect passed')
