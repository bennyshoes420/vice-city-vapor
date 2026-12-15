#!/usr/bin/env python3
"""PC-only installer format validation and parity with loose app/payload mirrors."""
import hashlib, json, pathlib, struct, subprocess, sys, tempfile, unittest
from unittest.mock import patch

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[1] / 'sdk/tools'))
import repo

def elf(section):
    names = b'\0.shstrtab\0.fruitbasket\0'
    shoff = 64 + len(section) + len(names)
    header = bytearray(64); header[:7] = b'\x7fELF\x02\x01\x01'
    struct.pack_into('<Q', header, 40, shoff)
    struct.pack_into('<HHH', header, 58, 64, 3, 1)
    sh = struct.Struct('<IIQQQQIIQQ')
    return bytes(header) + section + names + bytes(64) + sh.pack(1, 3, 0, 0, 64 + len(section), len(names), 0, 0, 1, 0) + sh.pack(11, 1, 2, 0, 64, len(section), 0, 0, 1, 0)

class InstallerTest(unittest.TestCase):
    def setUp(self):
        self.parts = {'APP_ELF': b'\x7fELFtest app', 'APP_JSON': json.dumps({
            'slug': 'test', 'name': 'Test App', 'version': '0.1', 'description': 'test',
            'changes': 'first', 'depends': ['radio']}).encode(), 'APP_ICON': bytes(range(256)) * 64}
        self.section, self.locations = repo.pack_installer(self.parts)
        self.elf = elf(self.section)

    def test_round_trip_with_and_without_icon(self):
        for icon in (True, False):
            parts = {k: v for k, v in self.parts.items() if icon or k != 'APP_ICON'}
            with self.subTest(icon=icon): self.assertEqual(repo.extract_installer(elf(repo.pack_installer(parts)[0])), parts)

    def test_each_part_checksum(self):
        for name, (offset, size) in self.locations.items():
            b = bytearray(self.section); b[offset + size // 2] ^= 1
            with self.subTest(part=name), self.assertRaisesRegex(ValueError, 'SHA256'):
                repo.extract_installer(elf(b))

    def test_invalid_toc(self):
        cases = []
        b = bytearray(self.section); b[0] ^= 1; cases.append(('magic', b))
        b = bytearray(self.section); struct.pack_into('<I', b, 8, 2); cases.append(('version', b))
        b = bytearray(self.section); struct.pack_into('<I', b, 12, 4); cases.append(('count', b))
        b = bytearray(self.section); struct.pack_into('<I', b, 16, 4); cases.append(('unknown', b))
        b = bytearray(self.section); struct.pack_into('<I', b, 16, 2); cases.append(('duplicate', b))
        b = bytearray(self.section); struct.pack_into('<Q', b, 20, len(b)); cases.append(('offset', b))
        b = bytearray(self.section); struct.pack_into('<Q', b, 28, len(b)); cases.append(('size', b))
        b = bytearray(self.section); struct.pack_into('<Q', b, 20, 0); cases.append(('metadata overlap', b))
        cases += [('truncated header', self.section[:10]), ('truncated entries', self.section[:30])]
        b = bytearray(self.section); b[self.locations['APP_ELF'][0] + self.locations['APP_ELF'][1]] = 1; cases.append(('NUL', b))
        for name, b in cases:
            with self.subTest(case=name), self.assertRaises(ValueError): repo.extract_installer(elf(b))
        parts = dict(self.parts); parts['APP_ELF'] = b'not an ELF'
        with self.assertRaisesRegex(ValueError, 'app is not an ELF'): repo.extract_installer(elf(repo.pack_installer(parts)[0]))
        # Valid checksums, but two entries claim the same data.
        b = bytearray(self.section)
        kind, offset, size, digest = repo.INSTALL_ENTRY.unpack_from(b, 16)
        repo.INSTALL_ENTRY.pack_into(b, 16 + repo.INSTALL_ENTRY.size, 2, offset, size, digest)
        with self.assertRaisesRegex(ValueError, 'overlapping'): repo.extract_installer(elf(b))

    def test_invalid_elf(self):
        for b in (b'not an ELF', self.elf[:63], self.elf[:-1], self.elf.replace(b'.fruitbasket', b'.otherbasket')):
            with self.subTest(size=len(b)), self.assertRaises(ValueError): repo.extract_installer(b)

    def test_slug_mismatch_writes_nothing(self):
        with tempfile.TemporaryDirectory() as root:
            pk = {}
            with self.assertRaisesRegex(ValueError, 'app.json says'):
                repo.install(root, pk, {'slug': 'other'}, self.elf)
            self.assertEqual(pk, {}); self.assertEqual(list(pathlib.Path(root).iterdir()), [])

    def test_mirror_parity_and_local_mode(self):
        for icon in (True, False):
            with self.subTest(icon=icon), tempfile.TemporaryDirectory() as root:
                parts = {k: v for k, v in self.parts.items() if icon or k != 'APP_ICON'}
                data = elf(repo.pack_installer(parts)[0]); pk_install, pk_app, pk_local = {}, {}, {}
                assets = {'install-test.elf': data, 'test.elf': parts['APP_ELF'], 'app.json': parts['APP_JSON']}
                if icon: assets['icon.bc7'] = parts['APP_ICON']
                release = json.dumps({'tag_name': 'v0.1', 'assets': [
                    {'name': name, 'browser_download_url': 'https://assets/' + name} for name in assets]}).encode()
                def fetch(url, accept=None): return release if url.startswith('https://api.github.com/') else assets[url.removeprefix('https://assets/')]
                m = {'slug': 'test', 'github': 'you/test'}
                with patch.object(repo, 'fetch', side_effect=fetch) as mocked:
                    repo.mirror(root + '/install', pk_install, dict(m, install='install-test.elf'))
                    self.assertEqual(mocked.call_count, 2)   # release API and exactly one asset
                    repo.mirror(root + '/app', pk_app, dict(m, app='test.elf'))
                source = pathlib.Path(root) / 'install-test.elf'; source.write_bytes(data)
                with patch.object(repo, 'fetch', side_effect=AssertionError('local mode fetched from GitHub')):
                    repo.mirror(root + '/local', pk_local, dict(m, install=source.name, file=str(source)))
                self.assertEqual(pk_install, pk_app); self.assertEqual(pk_install, pk_local)
                for entry in ('install', 'app', 'local'):
                    files = {str(p.relative_to(pathlib.Path(root) / entry)): p.read_bytes()
                             for p in (pathlib.Path(root) / entry).rglob('*') if p.is_file()}
                    if entry == 'install': expected = files
                    else: self.assertEqual(files, expected)

    def test_legacy_payload_mirror(self):
        release = json.dumps({'tag_name': 'v0.1', 'assets': [{'name': 'test.elf', 'browser_download_url': 'https://assets/test.elf'}]}).encode()
        with tempfile.TemporaryDirectory() as root, patch.object(repo, 'fetch', side_effect=[release, self.parts['APP_ELF']]):
            pk = {}; repo.mirror(root, pk, {'slug': 'test', 'name': 'Test Payload', 'github': 'you/test', 'asset': 'test.elf'})
            self.assertEqual(pk['test']['Kind'], 'payload')
            self.assertEqual(pk['test']['SHA256'], hashlib.sha256(self.parts['APP_ELF']).hexdigest())

    def test_payload_installer_parity(self):
        j = {'slug': 'test', 'name': 'Test Payload', 'version': '0.1', 'kind': 'payload',
             'description': 'radio', 'changes': 'Test 0.1', 'start': 'game', 'stop': 'clean',
             'running': 'udp 9118', 'update': 'live', 'homepage': 'https://github.com/you/test'}
        parts = {'APP_ELF': self.parts['APP_ELF'], 'APP_JSON': json.dumps(j).encode()}
        data = elf(repo.pack_installer(parts)[0])
        release = json.dumps({'tag_name': 'v0.1', 'name': j['changes'], 'assets': [
            {'name': 'test.elf', 'browser_download_url': 'https://assets/test.elf'},
            {'name': 'install-test.elf', 'browser_download_url': 'https://assets/install-test.elf'}]}).encode()
        def fetch(url, accept=None):
            if url.startswith('https://api.github.com/'): return release
            return data if url.endswith('/install-test.elf') else parts['APP_ELF']
        with tempfile.TemporaryDirectory() as root, patch.object(repo, 'fetch', side_effect=fetch):
            old, new = {}, {}
            repo.mirror(root + '/old', old, dict(j, github='you/test', asset='test.elf'))
            repo.mirror(root + '/new', new, {'slug': 'test', 'github': 'you/test', 'install': 'install-test.elf'})
            self.assertEqual({k: v for k, v in new['test'].items() if v}, {k: v for k, v in old['test'].items() if v})
            # Same-version refresh updates launch metadata without replacing the already-published ELF.
            j['start'] = 'boot'; parts['APP_JSON'] = json.dumps(j).encode(); parts['APP_ELF'] += b'new build'
            original = new['test']['SHA256']
            repo.install(root + '/new', new, {'slug': 'test'}, elf(repo.pack_installer(parts)[0]))
            self.assertEqual(new['test']['Start'], 'boot'); self.assertEqual(new['test']['SHA256'], original)

    def test_payload_installer_writes_without_launching(self):
        sdk = pathlib.Path(repo.__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory() as root:
            p = pathlib.Path(root); dest = p / 'data'
            j = {'slug': 'radio', 'name': 'Radio', 'version': '0.1', 'kind': 'payload',
                 'start': 'game', 'stop': 'clean', 'running': 'udp 9118', 'update': 'live'}
            (p / 'app.json').write_text(json.dumps(j))
            (p / 'app.elf').write_bytes(self.parts['APP_ELF'])
            subprocess.run([sys.executable, str(sdk / 'tools/payload.py'), str(p / 'app_gen.h'), str(p / 'app.json')], check=True)
            subprocess.run([sys.executable, str(sdk / 'tools/embed.py'), '--installer', str(p / 'install_gen.h'),
                            'APP_ELF=' + str(p / 'app.elf'), 'APP_JSON=' + str(p / 'app.json')], check=True)
            (p / 'notify.c').write_text('#include <stddef.h>\nstruct notify_req; int sceKernelSendNotificationRequest(int u, struct notify_req *r, size_t n, int f) { return 0; }\n')
            # Any loader connection would fail linking: no forbidden_socket implementation exists.
            subprocess.run(['cc', '-Dsocket=forbidden_socket', '-DFB_ROOT="' + str(dest) + '"',
                            '-I' + str(p), '-I' + str(sdk / 'runtime'), str(sdk / 'runtime/install.c'),
                            str(p / 'notify.c'), '-o', str(p / 'install')], check=True)
            subprocess.run([str(p / 'install')], check=True)
            installed = dest / 'apps/radio'
            self.assertEqual((installed / 'app.elf').read_bytes(), self.parts['APP_ELF'])
            self.assertEqual((installed / 'app.json').read_bytes(), (p / 'app.json').read_bytes())
            for name in ('disabled', 'stop', 'started', 'booted'): (installed / name).write_text('keep')
            subprocess.run([str(p / 'install')], check=True)
            for name in ('disabled', 'stop', 'started', 'booted'): self.assertEqual((installed / name).read_text(), 'keep')

    def test_unknown_package_kind_rejected(self):
        parts = dict(self.parts)
        j = json.loads(parts['APP_JSON']); j['kind'] = 'host'; parts['APP_JSON'] = json.dumps(j).encode()
        with tempfile.TemporaryDirectory() as root, self.assertRaisesRegex(ValueError, 'package kind'):
            repo.install(root, {}, {'slug': 'test'}, elf(repo.pack_installer(parts)[0]))

    def test_standalone_store_workflow(self):
        # FruitBasket-repo's sparse checkout takes repo.py alone from sdk/tools.
        with tempfile.TemporaryDirectory() as root:
            path = pathlib.Path(root)
            (path / 'repo.py').write_text(pathlib.Path(repo.__file__).read_text())
            (path / 'install-test.elf').write_bytes(self.elf)
            (path / 'mirrors.json').write_text(json.dumps([{'slug': 'test', 'install': 'install-test.elf',
                                                          'file': str(path / 'install-test.elf')}]))
            subprocess.run([sys.executable, 'repo.py', 'store', '--mirrors', 'mirrors.json'], cwd=root,
                           check=True, capture_output=True)
            stanza = repo.stanzas((path / 'store/Packages').read_text())[0]
            self.assertEqual((path / 'store' / stanza['Filename']).read_bytes(), self.parts['APP_ELF'])

    def inc_parts(self):
        j = {'slug': 'radio', 'name': 'Radio', 'version': '0.2', 'kind': 'payload', 'start': 'game',
             'stop': 'clean', 'running': 'udp 9118', 'update': 'live'}
        return dict(self.parts, INC_ELF=b'\x7fELFradio', INC_JSON=json.dumps(j).encode()), j

    def test_included_payload_round_trip_and_checks(self):
        parts, j = self.inc_parts()
        self.assertEqual(repo.extract_installer(elf(repo.pack_installer(parts)[0])), parts)
        for drop in ('INC_ELF', 'INC_JSON'):
            half = {k: v for k, v in parts.items() if k != drop}
            with self.subTest(missing=drop), self.assertRaisesRegex(ValueError, 'both its ELF and JSON'):
                repo.extract_installer(elf(repo.pack_installer(half)[0]))
        bad = dict(parts, INC_JSON=json.dumps(dict(j, kind='')).encode())
        with self.assertRaisesRegex(ValueError, 'kind payload'): repo.extract_installer(elf(repo.pack_installer(bad)[0]))

    def test_one_installer_gives_both_packages(self):
        parts, j = self.inc_parts()
        one = elf(repo.pack_installer(parts)[0])
        app_only = elf(repo.pack_installer({k: v for k, v in parts.items() if not k.startswith('INC_')})[0])
        radio_only = elf(repo.pack_installer({'APP_ELF': parts['INC_ELF'], 'APP_JSON': parts['INC_JSON']})[0])
        with tempfile.TemporaryDirectory() as root:
            both, apart = {}, {}
            for slug in ('test', 'radio'): repo.install(root + '/one', both, {'slug': slug}, one)
            repo.install(root + '/two', apart, {'slug': 'test'}, app_only)
            repo.install(root + '/two', apart, {'slug': 'radio'}, radio_only)
            self.assertEqual(both, apart)
            self.assertEqual(both['radio']['Update'], 'live'); self.assertEqual(both['test']['Depends'], 'radio')
            with self.assertRaisesRegex(ValueError, 'app.json says'): repo.install(root + '/one', both, {'slug': 'other'}, one)

    def test_app_installer_writes_included_payload(self):
        sdk = pathlib.Path(repo.__file__).resolve().parents[1]
        parts, j = self.inc_parts()
        with tempfile.TemporaryDirectory() as root:
            p = pathlib.Path(root); dest = p / 'data'
            for name, b in (('app.elf', parts['APP_ELF']), ('app.json', parts['APP_JSON']), ('icon.bc7', parts['APP_ICON']),
                            ('radio.elf', parts['INC_ELF']), ('radio.json', parts['INC_JSON'])): (p / name).write_bytes(b)
            (p / 'app_gen.h').write_text('#define APP_SLUG "test"\n#define APP_NAME "Test App"\n#define APP_VERSION "0.1"\n')
            subprocess.run([sys.executable, str(sdk / 'tools/payload.py'), '--prefix', 'INC', str(p / 'inc_gen.h'), str(p / 'radio.json')], check=True)
            subprocess.run([sys.executable, str(sdk / 'tools/embed.py'), '--installer', str(p / 'install_gen.h'),
                            'APP_ELF=' + str(p / 'app.elf'), 'APP_JSON=' + str(p / 'app.json'), 'APP_ICON=' + str(p / 'icon.bc7'),
                            'INC_ELF=' + str(p / 'radio.elf'), 'INC_JSON=' + str(p / 'radio.json')], check=True)
            (p / 'stubs.c').write_text('#include <stddef.h>\nstruct notify_req; int sceKernelSendNotificationRequest(int u, struct notify_req *r, size_t n, int f) { return 0; }\n'
                                       'int fake_socket(int a, int b, int c) { return -1; }\n')   # (no ELF loader: not started)
            subprocess.run(['cc', '-Dsocket=fake_socket', '-DFB_ROOT="' + str(dest) + '"', '-I' + str(p), '-I' + str(sdk / 'runtime'),
                            str(sdk / 'runtime/install.c'), str(p / 'stubs.c'), '-o', str(p / 'install')], check=True)
            subprocess.run([str(p / 'install')], check=True)
            for slug, files in (('test', ('app.elf', 'app.json', 'icon.bc7')), ('radio', ('radio.elf', 'radio.json'))):
                for src, dst in zip(files, ('app.elf', 'app.json', 'icon.bc7')):
                    self.assertEqual((dest / 'apps' / slug / dst).read_bytes(), (p / src).read_bytes())
            self.assertFalse((dest / 'apps/radio/icon.bc7').exists())
            self.assertNotIn('Radio', (dest / 'apps/test/install.log').read_text())

if __name__ == '__main__': unittest.main()
