#!/usr/bin/env python3
"""payload.py [--prefix INC] <out.h> [<app.json>]: installer constants for a non-phone payload.
APP (default): the installer's own package (#define APP_PAYLOAD). INC: a payload an app's installer carries
(app.mk INCLUDE_ELF / INCLUDE_JSON); with no app.json the header is empty."""
import json, pathlib, re, sys

args = sys.argv[1:]; prefix = 'APP'
if args[:1] == ['--prefix']: prefix = args[1]; args = args[2:]
text = ''
if len(args) > 1:
    j = json.loads(pathlib.Path(args[1]).read_text())
    if j.get('kind') != 'payload' or not re.fullmatch(r'[a-z0-9_]{1,23}', j['slug']):
        raise ValueError('expected kind payload and a slug of 1..23 lowercase letters, digits or underscores')
    text = ('#define APP_PAYLOAD 1\n' if prefix == 'APP' else '') + ''.join(
        '#define %s_%s %s\n' % (prefix, key.upper(), json.dumps(j[key])) for key in ('slug', 'name', 'version'))
out = pathlib.Path(args[0])
if not out.exists() or out.read_text() != text: out.write_text(text)
