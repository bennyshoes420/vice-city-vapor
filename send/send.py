#!/usr/bin/env python3
"""send.py <console ip> <payload.elf> [port=9021]: send a payload to the console's ELF loader."""
import socket, sys
host, path = sys.argv[1], sys.argv[2]; port = int(sys.argv[3]) if len(sys.argv) > 3 else 9021
data = open(path, 'rb').read()
with socket.create_connection((host, port), timeout=10) as c: c.sendall(data)
print('sent %s (%d bytes) to %s:%d' % (path, len(data), host, port))
