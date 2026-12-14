#!/usr/bin/env python3
"""repo.py <repo dir> [--mirrors mirrors.json] <app dir>...: add the apps' builds (build/app.json + build/<APP>.elf)
to a FruitBasket repo, and each mirror's latest GitHub release (a payload: an ELF without a phone app).

A repo is a folder served over HTTPS (e.g. a public GitHub repo: its source URL is the repo's page, github.com/<user>/<repo>):
  Release                          Label: the source's name (Origin, Description)
  Packages                         one stanza per app, a blank line between: Package (slug), Name, Version, Date,
                                   Description (one line: the lists show 95 characters), Depiction (what the app is, for
                                   its page: lines), Changes (what's new: lines), Author (who made it: app.json's author, or
                                   the mirror's), Filename, Size, SHA256, Icon + IconSHA256 (if the app has one), Readme (its README page:
                                   a markdown file, "#" headings, "- " lists, *italic*),
                                   Depends (packages installed first), Kind (payload: no phone app; else an app),
                                   Start (payload: now = at install, boot = loaded before the game: from the next
                                   boot / phoned run on, game = with each game session), Stop (payload: clean = it stops
                                   when uninstalled, its <dir>/stop; kill = ended by its Running name; else it runs until a restart),
                                   Restart (an update: required = the user is told to close the game, recommended = the
                                   page says so), Running (payload: how to tell it already runs, so it isn't sent twice -
                                   "name <process>", "udp <port>" / "tcp <port>" (its single-instance port), "lock <pid file>",
                                   ";" between), Update (payload: when a new build replaces a running copy - default: once the
                                   game is closed, phoned ends the old one per Stop, then sends it; takeover = the same wait,
                                   but the new build replaces the old one itself; live = at once, even mid-game). Kind host: phoned itself (repo/phoned.json), installed to apps/phoned
  apps/<slug>/<slug>_<version>_<sha8>.elf
  apps/<slug>/icon_<sha12>.bc7     the app's icon for FruitBasket's lists: 128 x 128 BC7 in the game's texture layout (16384 bytes);
                                   named by its hash, so FruitBasket keeps it (cache/icons/<sha256>.bc7) until IconSHA256 changes
A value with lines continues on lines that start with a space (" ." for an empty line), as in Debian / Cydia repos;
FruitBasket before 0.2.7 shows only the first. Date is set when a version first enters the repo. Older builds' files are removed, but for the one before (lists
fetched before a push still name it).
mirrors.json: [{"slug", "name", "github": "owner/repo", "asset": "file.elf", "description", "start": "now" | "boot" | "game", "stop"?: "clean" | "kill", "running"?, "update"?: "takeover" | "live", "author"?}]:
  a payload from the repo's latest GitHub release; {"slug", "github", "app": "x.elf"}: a phone app from it (the release
  also carries its app.json and, if it has one, icon.bc7; name, version, description, changes and depends come from app.json).
  {"slug", "github", "install": "install-x.elf"}: an app or payload from its SDK installer (ELF, app.json and optional icon).
  Add "file": "~/path/install-x.elf" to an install entry to read a local build instead, without GitHub.
local.json (same list, git-ignored): {"slug", "name", "file": "~/path/x.elf", ...} - a payload built on this machine (version: its date).
the release's tag (its last "-" part, a leading v dropped) is the version, its title the changes. For any entry taken
from a GitHub release, the release's notes are its Changes (as plain lines, cut past about 480 characters), when it has
notes, its README is its README page (an app built here: README.md in its folder; any entry: "readme": a path) (Readme: a cleaned-up copy) and a "## Description" section in it (any heading level) is its Depiction. Any entry may also set
"description", "depiction" and "author": they replace the app's own and the README's. GITHUB_TOKEN, if set, is
sent to the GitHub API (its limit without one is 60 requests an hour per address).
make repo runs this with every app (and the repo's own mirrors.json, if it has one); FruitBasket-repo's workflow runs it
with its mirrors.json alone, on a schedule."""
import datetime, glob, hashlib, json, os, re, shutil, struct, sys, time, urllib.request

# Installer section v1 (docs/internals.md). Shared with embed.py; keep repo.py standalone for store workflows.
INSTALL_SECTION = b'.fruitbasket'
INSTALL_MAGIC = b'FBAPP\0\r\n'
INSTALL_HEADER = struct.Struct('<8sII')
INSTALL_ENTRY = struct.Struct('<IQQ32s')
INSTALL_PARTS = {1: 'APP_ELF', 2: 'APP_JSON', 3: 'APP_ICON', 4: 'INC_ELF', 5: 'INC_JSON'}   # INC_*: a payload the app needs, installed with it

def pack_installer(parts):
    """Return section bytes and {C name: (offset, size)} for embed.py."""
    offset = INSTALL_HEADER.size + INSTALL_ENTRY.size * len(parts)
    entries, data, locations = [], [], {}
    for kind, name in INSTALL_PARTS.items():
        if name not in parts: continue
        b = parts[name]
        entries.append(INSTALL_ENTRY.pack(kind, offset, len(b), hashlib.sha256(b).digest()))
        locations[name] = (offset, len(b))
        data.append(b + b'\0'); offset += len(b) + 1
    return INSTALL_HEADER.pack(INSTALL_MAGIC, 1, len(entries)) + b''.join(entries + data), locations

def installer_section(elf):
    """Find exactly one .fruitbasket section through the ELF section table."""
    if len(elf) < 64 or elf[:7] != b'\x7fELF\x02\x01\x01':
        raise ValueError('installer is not an ELF64 little-endian file')
    shoff = struct.unpack_from('<Q', elf, 40)[0]
    entsize, count, strings = struct.unpack_from('<HHH', elf, 58)
    if entsize != 64 or not count or strings >= count or shoff < 64 or shoff + count * entsize > len(elf):
        raise ValueError('invalid installer ELF section table')
    headers = [struct.unpack_from('<IIQQQQIIQQ', elf, shoff + i * entsize) for i in range(count)]
    def content(h):
        offset, size = h[4:6]
        if offset + size > len(elf): raise ValueError('installer ELF section out of bounds')
        return elf[offset:offset + size]
    if headers[strings][1] != 3: raise ValueError('invalid installer ELF section names')
    names = content(headers[strings]); found = []
    for h in headers:
        end = names.find(b'\0', h[0])
        if h[0] >= len(names) or end < 0: raise ValueError('invalid installer ELF section name')
        if names[h[0]:end] == INSTALL_SECTION:
            if h[1] != 1: raise ValueError('installer package is not a data section')
            found.append(content(h))
    if len(found) != 1: raise ValueError('expected one .fruitbasket installer section')
    return found[0]

def extract_installer(elf):
    """Validate the TOC and every part; return {C name: original file bytes}."""
    b = installer_section(elf)
    if len(b) < INSTALL_HEADER.size: raise ValueError('truncated installer TOC')
    magic, version, count = INSTALL_HEADER.unpack_from(b)
    if magic != INSTALL_MAGIC or version != 1 or not 2 <= count <= len(INSTALL_PARTS):
        raise ValueError('unsupported installer TOC magic, version or part count')
    end = INSTALL_HEADER.size + count * INSTALL_ENTRY.size
    if end > len(b): raise ValueError('truncated installer TOC entries')
    parts, ranges = {}, []
    for i in range(count):
        kind, offset, size, digest = INSTALL_ENTRY.unpack_from(b, INSTALL_HEADER.size + i * INSTALL_ENTRY.size)
        if kind not in INSTALL_PARTS or INSTALL_PARTS[kind] in parts: raise ValueError('unknown or duplicate installer part')
        if offset < end or not size or offset + size >= len(b) or b[offset + size] != 0:
            raise ValueError('installer part out of bounds or missing NUL')
        if any(offset < hi and lo < offset + size + 1 for lo, hi in ranges):
            raise ValueError('overlapping installer parts')
        data = b[offset:offset + size]
        if hashlib.sha256(data).digest() != digest: raise ValueError('installer part SHA256 mismatch: ' + INSTALL_PARTS[kind])
        parts[INSTALL_PARTS[kind]] = data; ranges.append((offset, offset + size + 1))
    if 'APP_ELF' not in parts or 'APP_JSON' not in parts: raise ValueError('missing installer app ELF or JSON')
    if parts['APP_ELF'][:4] != b'\x7fELF': raise ValueError('installer app is not an ELF')
    if ('INC_ELF' in parts) != ('INC_JSON' in parts): raise ValueError('installer payload needs both its ELF and JSON')
    if 'INC_ELF' in parts:
        if parts['INC_ELF'][:4] != b'\x7fELF': raise ValueError('installer payload is not an ELF')
        if json.loads(parts['INC_JSON']).get('kind') != 'payload': raise ValueError('installer payload has no kind payload')
    return parts

def stanzas(text):
    out = []
    for block in re.split(r'\n[ \t]*\n', text.strip()):
        d = {}; k = None
        for line in block.splitlines():
            if line[:1] in (' ', '\t') and k:   # a continuation line (Debian / Cydia style; " ." is an empty line)
                t = line.strip(); d[k] += '\n' + ('' if t == '.' else t)
            elif ':' in line: k, v = line.split(':', 1); k = k.strip(); d[k] = v.strip()
        if d.get('Package'): out.append(d)
    return out

def field_text(k, v):
    """One Packages field: a value with lines goes on as continuation lines (" ." for an empty one)."""
    lines = v.strip().split('\n')
    return '%s: %s\n' % (k, lines[0].strip()) + ''.join(' %s\n' % (l.strip() or '.') for l in lines[1:])

NOTES_MAX = 840   # FruitBasket's page shows about this much of What's New (two texts, with "more")
DEPICT_MAX = NOTES_MAX   # and of a depiction
def notes(body, blank=False, most=NOTES_MAX, heads=False):
    """Markdown (a GitHub release's notes, a README section) as plain lines for the store: images, html and code blocks
    dropped, links, emphasis and code to plain text, headings dropped, list items as "- ", a paragraph's lines joined
    (as GitHub shows them), blank lines dropped (blank: one kept between paragraphs); cut at a line (with "...") past
    NOTES_MAX. '' for none. heads: headings kept as "# " to "### " lines, *italic* kept (a README page)."""
    out, para, fence = [], False, False
    for l in re.sub(r'<!--.*?-->', '', (body or '').replace('\r', ''), flags=re.S).split('\n'):
        if re.match(r'^\s*(```|~~~)', l): fence = not fence; para = False; continue
        if fence: continue
        l = re.sub(r'!\[[^\]]*\]\([^)]*\)', '', l)            # images
        l = re.sub(r'\[([^\]]*)\]\([^)]*\)', r'\1', l)          # [text](url)
        l = re.sub(r'<[^>]+>', '', l)                            # html
        l = re.sub(r'(?<=\S)\s+([.,;:!?])(?=\s|$)', r'\1', re.sub(r'  +', ' ', l))   # the gaps a picture or link left
        l = re.sub(r'(\*\*|__|`)', '', l)                       # bold, code
        l = re.sub(r'(?<!\w)_([^_\s][^_]*?)_(?!\w)', r'*\1*', l)    # italic: *x* (heads: kept for the README page, else plain)
        if not heads: l = re.sub(r'(?<![\w*])\*([^*\s][^*]*?)\*(?![\w*])', r'\1', l)
        h = re.match(r'^\s*(#{1,6})\s*(.*?)\s*#*\s*$', l)
        if h:                                                    # headings: dropped (the page has its own), or "# " to "### "
            para = False
            if heads and h.group(2): out += ([''] if out and out[-1] else []) + ['#' * min(len(h.group(1)), 3) + ' ' + h.group(2), '']
            continue
        if re.match(r'^\s*\|?\s*:?-{3,}', l): continue            # a table's |---|---| line
        row = l.strip().startswith('|')                         # a table row: its cells with dots between, a line each
        if row: l = ' \u00b7 '.join(c.strip() for c in l.strip().strip('|').split('|'))
        item = row or re.match(r'^\s*([-*+]|\d+[.)])\s+', l)
        l = re.sub(r'^\s*[-*+]\s+', '- ', l).strip()            # list items
        if not l:
            if para and blank: out.append('')
            para = False; continue
        if para and not item: out[-1] += ' ' + l                # the paragraph (or list item) goes on
        else: out.append(l)
        para = True
    while out and not out[-1]: out.pop()
    text = ''
    for l in out:
        if len(text) + len(l) + 1 > most: text += '\n...' if text else l[:most - 3] + '...'; break
        text += ('\n' if text else '') + l
    return text

README_MAX = 24000   # FruitBasket's README page: about this much (its pages hold about 2 KB each)
def readme_page(md):
    """A README as FruitBasket's README page shows it: "# " / "## " / "### " headings, paragraphs and "- " lists with a
    blank line between, *italic*; pictures, links' addresses, html and code blocks left out."""
    return notes(md, blank=True, most=README_MAX, heads=True)

def readme(github):   # its README (markdown; '' if GitHub fails: the app's own depiction stays, no README page)
    try: return fetch('https://api.github.com/repos/%s/readme' % github, 'application/vnd.github.raw').decode('utf-8', 'replace')
    except Exception as e: print('%s: README not read (%s)' % (github, e)); return ''

def put_readme(repo, d, text):
    """text (readme_page()) as apps/<slug>/README_<hash>.md, named in the stanza's Readme (the one before kept, as put())."""
    slug = d['Package']; rel = 'apps/%s/README_%s.md' % (slug, hashlib.sha256(text.encode()).hexdigest()[:8])
    dst = os.path.join(repo, rel); os.makedirs(os.path.dirname(dst), exist_ok=True)
    keep = os.path.join(repo, d.get('Readme') or '-')
    for old in glob.glob(os.path.join(repo, 'apps', slug, 'README_*.md')):
        if old not in (dst, keep): os.remove(old)
    open(dst, 'w').write(text + '\n'); d['Readme'] = rel

def readme_intro(md):
    """A README's opening: what comes after its title and before its first other heading, as notes() text."""
    lines, seen = [], False
    for l in (md or '').replace('\r', '').split('\n'):
        h = re.match(r'^(#{1,6})\s', l)
        if h and (seen or len(h.group(1)) > 1): break
        if h: seen = True; continue
        lines.append(l)
    return notes('\n'.join(lines), blank=True, most=DEPICT_MAX)

def short(t, n=95):   # t cut at a word with "..." to fit the store's lists
    return t if len(t) <= n else t[:n - 3].rsplit(' ', 1)[0].rstrip(' ,;:-') + '...'

def about(github):   # the GitHub repo's About line ('' if none or GitHub fails)
    try: return (json.loads(fetch('https://api.github.com/repos/%s' % github, 'application/vnd.github+json')).get('description') or '').strip()
    except Exception as e: print('%s: About not read (%s)' % (github, e)); return ''

def local_readme(repo, d, path):
    """A package built here: its README (if path exists) as its README page, and its depiction as for a mirror's."""
    path = os.path.expanduser(path)
    if not d or not os.path.exists(path): return
    md = open(path, encoding='utf-8', errors='replace').read()
    dep = readme_section(md) or (not d.get('Depiction') and readme_intro(md))
    if dep: d['Depiction'] = dep
    if readme_page(md): put_readme(repo, d, readme_page(md))

def readme_section(md, name='Description'):
    """A README's "## Description" section (any heading level, up to the next heading as big), as notes() text."""
    lines, take, lvl = [], False, 0
    for l in (md or '').replace('\r', '').split('\n'):
        h = re.match(r'^(#{1,6})\s+(.*?)\s*#*\s*$', l)
        if h and take and len(h.group(1)) <= lvl: break
        if h and not take and h.group(2).strip().lower() == name.lower(): take, lvl = True, len(h.group(1)); continue
        if take: lines.append(l)
    return notes('\n'.join(lines), blank=True, most=DEPICT_MAX)

def fetch(url, accept=None):
    h = {'User-Agent': 'FruitBasket-repo', **({'Accept': accept} if accept else {})}
    if url.startswith('https://api.github.com/') and os.environ.get('GITHUB_TOKEN'): h['Authorization'] = 'Bearer ' + os.environ['GITHUB_TOKEN']
    rq = urllib.request.Request(url, headers=h)
    with urllib.request.urlopen(rq, timeout=60) as r: return r.read()

def put(repo, pk, slug, ver, b, fields):
    """b (an ELF) into the repo as <slug>_<ver>.elf; the package's stanza from fields."""
    # the name carries part of its hash: a rebuild of the same version gets a new URL (raw.githubusercontent.com's cache
    # served the old file under the old name for minutes: its SHA256 didn't match the new Packages)
    rel = 'apps/%s/%s_%s_%s.elf' % (slug, slug, ver, hashlib.sha256(b).hexdigest()[:8])
    dst = os.path.join(repo, rel); os.makedirs(os.path.dirname(dst), exist_ok=True)
    keep = os.path.join(repo, pk.get(slug, {}).get('Filename', '-'))   # the build before: lists fetched before this push still name it
    for old in glob.glob(os.path.join(repo, 'apps', slug, '*.elf')):
        if old not in (dst, keep): os.remove(old)
    open(dst, 'wb').write(b)
    prev = pk.get(slug, {})
    date = prev['Date'] if prev.get('Version') == ver and prev.get('Date') else datetime.date.today().isoformat()
    pk[slug] = dict({'Package': slug, 'Version': ver, 'Date': date}, **fields, Filename=rel, Size=str(len(b)), SHA256=hashlib.sha256(b).hexdigest())
    print('%-12s %-8s %s %7d bytes' % (slug, ver, date, len(b)))

def local(repo, pk, m):   # {"slug", "name", "file": "~/path/x.elf", "description", "start", "version"?}: a payload built here
    f = os.path.expanduser(m['file']); b = open(f, 'rb').read(); assert b[:4] == b'\x7fELF', (f, 'not an ELF')
    ver = m.get('version') or (open(m['version_file']).read().strip() if m.get('version_file') else time.strftime('%Y%m%d.%H%M', time.localtime(os.path.getmtime(f))))
    prev = pk.get(m['slug'], {})
    fields = {'Name': m['name'], 'Description': m.get('description', ''), 'Depiction': m.get('depiction', ''), 'Changes': m.get('changes', ''), 'Author': m.get('author', ''),
              'Kind': m.get('kind', 'payload'), 'Start': m.get('start', '' if m.get('kind') == 'host' else 'now'), 'Stop': m.get('stop', ''),
              'Restart': m.get('restart', ''), 'Running': m.get('running', ''), 'Update': m.get('update', ''), 'Homepage': m.get('homepage', '')}
    if prev.get('SHA256') == hashlib.sha256(b).hexdigest() and prev.get('Version') == ver:   # (its stanza still follows the json)
        prev.update(fields); print('%-12s %-8s (unchanged)' % (m['slug'], prev['Version'])); return
    put(repo, pk, m['slug'], ver, b, fields)

def app(repo, pk, j, elf, ic):
    """A phone app (app.json j, its ELF bytes, its icon bytes or None) into the repo."""
    slug, ver = j['slug'], j['version']; icon = ih = ''
    os.makedirs(os.path.join(repo, 'apps', slug), exist_ok=True)
    if ic is not None:   # named by its hash: a file name never changes content, so clients (and caches) keep it until IconSHA256 changes
        ih = hashlib.sha256(ic).hexdigest(); icon = 'apps/%s/icon_%s.bc7' % (slug, ih[:12])
        keep = os.path.join(repo, pk.get(slug, {}).get('Icon') or '-')   # the one before: lists fetched before this push still name it
        for old in glob.glob(os.path.join(repo, 'apps', slug, 'icon*.bc7')):
            if old not in (os.path.join(repo, icon), keep): os.remove(old)
        open(os.path.join(repo, icon), 'wb').write(ic)
    fields = {'Name': j['name'], 'Description': j.get('description', ''), 'Depiction': j.get('depiction', ''), 'Changes': j.get('changes', ''), 'Author': j.get('author', ''),
              'Icon': icon, 'IconSHA256': ih, 'Depends': ', '.join(j.get('depends', []))}
    prev = pk.get(slug, {})
    if elf is None: prev.update(fields); print('%-12s %-8s (latest release, already here)' % (slug, ver)); return
    put(repo, pk, slug, ver, elf, fields)

def install(repo, pk, m, b):
    parts = extract_installer(b)
    j, elf, icon = json.loads(parts['APP_JSON']), parts['APP_ELF'], parts.get('APP_ICON')
    if 'INC_JSON' in parts and json.loads(parts['INC_JSON'])['slug'] == m['slug']:   # the payload it carries
        j, elf, icon = json.loads(parts['INC_JSON']), parts['INC_ELF'], None
    if j['slug'] != m['slug']: raise ValueError('%s: app.json says %s' % (m['slug'], j['slug']))
    if j.get('kind', '') not in ('', 'payload'): raise ValueError('unsupported installer package kind')
    prev = pk.get(m['slug'], {})
    here = prev.get('Version') == j['version'] and os.path.exists(os.path.join(repo, prev.get('Filename', '-')))
    if j.get('kind') == 'payload':
        fields = {'Name': j['name'], 'Description': j.get('description', ''), 'Depiction': j.get('depiction', ''), 'Changes': j.get('changes', ''), 'Author': j.get('author', ''),
                  'Kind': 'payload', 'Start': j.get('start', 'now'), 'Stop': j.get('stop', ''),
                  'Restart': j.get('restart', ''), 'Running': j.get('running', ''), 'Update': j.get('update', ''),
                  'Homepage': j.get('homepage', ''), 'Depends': ', '.join(j.get('depends', []))}
        if here:
            prev.update(fields); print('%-12s %-8s (latest release, already here)' % (m['slug'], j['version'])); return
        return put(repo, pk, j['slug'], j['version'], elf, fields)
    return app(repo, pk, j, None if here else elf, icon)

def mirror(repo, pk, m):
    if 'install' in m and 'file' in m:   # local installer, no GitHub request
        with open(os.path.expanduser(m['file']), 'rb') as f: b = f.read()
        return install(repo, pk, m, b)
    if 'file' in m: return local(repo, pk, m)
    r = json.loads(fetch('https://api.github.com/repos/%s/releases/latest' % m['github'], 'application/vnd.github+json'))
    m['_notes'] = notes(r.get('body'))   # (main: What's New from the release's notes, over the app's one line)
    assets = {x['name']: x['browser_download_url'] for x in r['assets']}
    if 'install' in m:
        if m['install'] not in assets: raise ValueError('%s %s: no installer %s' % (m['github'], r['tag_name'], m['install']))
        return install(repo, pk, m, fetch(assets[m['install']]))
    if 'app' in m:   # a phone app: its ELF, app.json and icon.bc7 from the release
        assert m['app'] in assets and 'app.json' in assets, '%s %s: no %s / app.json' % (m['github'], r['tag_name'], m['app'])
        j = json.loads(fetch(assets['app.json'])); assert j['slug'] == m['slug'], (m['slug'], 'app.json says', j['slug'])
        ic = fetch(assets['icon.bc7']) if 'icon.bc7' in assets else None
        prev = pk.get(m['slug'], {})
        here = prev.get('Version') == j['version'] and os.path.exists(os.path.join(repo, prev.get('Filename', '-')))
        elf = None if here else fetch(assets[m['app']])
        assert elf is None or elf[:4] == b'\x7fELF', 'not an ELF'
        return app(repo, pk, j, elf, ic)
    ver = re.sub(r'^v(?=\d)', '', r['tag_name'].rsplit('-', 1)[-1])
    assert m['asset'] in assets, '%s %s: no asset %s' % (m['github'], r['tag_name'], m['asset'])
    if pk.get(m['slug'], {}).get('Version') == ver and os.path.exists(os.path.join(repo, pk[m['slug']].get('Filename', '-'))):
        pk[m['slug']].update({'Name': m['name'], 'Description': m.get('description', ''), 'Start': m.get('start', 'now'), 'Stop': m.get('stop', ''), 'Running': m.get('running', ''), 'Update': m.get('update', '')})
        print('%-12s %-8s (latest release, already here)' % (m['slug'], ver)); return
    b = fetch(assets[m['asset']]); assert b[:4] == b'\x7fELF', 'not an ELF'
    put(repo, pk, m['slug'], ver, b, {'Name': m['name'], 'Description': m.get('description', ''), 'Changes': r.get('name') or r['tag_name'], 'Author': m.get('author', ''),
                                      'Kind': 'payload', 'Start': m.get('start', 'now'), 'Stop': m.get('stop', ''), 'Running': m.get('running', ''), 'Update': m.get('update', ''), 'Homepage': 'https://github.com/%s' % m['github']})

def main():
    args = sys.argv[2:]; repo = sys.argv[1]; mirrors = []
    while args[:1] == ['--mirrors']: mirrors += json.load(open(args[1])); args = args[2:]
    apps = args
    os.makedirs(repo, exist_ok=True)
    pf = os.path.join(repo, 'Packages')
    pk = {d['Package']: d for d in stanzas(open(pf).read())} if os.path.exists(pf) else {}
    for a in apps:
        j = json.load(open(os.path.join(a, 'build', 'app.json')))
        elf = [e for e in glob.glob(os.path.join(a, 'build', '*.elf')) if not os.path.basename(e).startswith('install-')]
        assert len(elf) == 1, (a, elf)
        ib = os.path.join(a, 'build', 'icon.bc7')
        app(repo, pk, j, open(elf[0], 'rb').read(), open(ib, 'rb').read() if os.path.exists(ib) else None)
        local_readme(repo, pk.get(j['slug']), os.path.join(a, 'README.md'))   # (a link to the project's README works too)
    for m in mirrors:
        mirror(repo, pk, m)
        d = pk.get(m['slug'])
        if not d: continue
        # the store's text with no extra work: the README's "## Description" (else, without the app's own depiction, its
        # opening) and the README page from the README, the GitHub About line and owner when the app has no description
        # or author; mirrors.json's own text over all of them
        if m.get('readme'): local_readme(repo, d, m['readme'])   # a local package's README (a path)
        gh = m.get('github') if 'file' not in m and not m.get('readme') else None
        md = readme(gh) if gh else ''
        dep = readme_section(md) or (not d.get('Depiction') and readme_intro(md))
        if dep: d['Depiction'] = dep
        if md and readme_page(md): put_readme(repo, d, readme_page(md))
        if gh and not d.get('Description') and not m.get('description'): d['Description'] = short(about(gh))
        if gh and not d.get('Author') and not m.get('author'): d['Author'] = gh.split('/')[0]
        for k in ('author', 'description', 'depiction'):   # the mirror's own text, over the app's
            if m.get(k): d[k.capitalize()] = m[k]
        if m.get('_notes'): d['Changes'] = m['_notes']
    with open(pf, 'w') as f:
        for d in sorted(pk.values(), key=lambda d: d['Package']):
            f.write(''.join(field_text(k, v) for k, v in d.items() if v and v.strip()) + '\n')
    rf = os.path.join(repo, 'Release')
    if not os.path.exists(rf):
        open(rf, 'w').write('Origin: FruitBasket\nLabel: FruitBasket Repo\nDescription: Apps for the GTA VI phone\n')

if __name__ == '__main__':
    main()
