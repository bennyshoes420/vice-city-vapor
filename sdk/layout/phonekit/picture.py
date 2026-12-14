"""Pictures: an app's own images (PNG/JPG files) painted into game textures at runtime.

Home icons go through the game's gallery queue. An ordinary app.picture() borrows a texture: the build encodes the image into the texture's format
(BC7, the GPU's tiled block order) and the host writes it over the texture's pixels while the app runs (and puts the
original back when it stops). The UI finds a texture by key = MurmurHash3_x64_128(name, seed 0), first half; the host
looks the key up the same way. Borrowed textures (POOL) are ones the player never sees otherwise."""
import struct
import numpy as np

M64 = (1 << 64) - 1
def key(name):
    """The game's 64-bit texture key of a TiledTextureId name (MurmurHash3 x64 128, seed 0, first 64 bits).
    MurmurHash3 is by Austin Appleby (https://github.com/aappleby/smhasher, public domain)."""
    b = name.encode(); n = len(b); c1, c2 = 0x87c37b91114253d5, 0x4cf5ad432745937f; h1 = h2 = 0
    rotl = lambda x, r: ((x << r) | (x >> (64 - r))) & M64
    def fmix(k): k ^= k >> 33; k = k * 0xff51afd7ed558ccd & M64; k ^= k >> 33; k = k * 0xc4ceb9fe1a85ec53 & M64; return k ^ (k >> 33)
    for i in range(n // 16):
        k1, k2 = struct.unpack_from('<QQ', b, i * 16)
        h1 ^= rotl(k1 * c1 & M64, 31) * c2 & M64; h1 = (rotl(h1, 27) + h2) * 5 + 0x52dce729 & M64
        h2 ^= rotl(k2 * c2 & M64, 33) * c1 & M64; h2 = (rotl(h2, 31) + h1) * 5 + 0x38495ab5 & M64
    t = b[n // 16 * 16:]; k1 = k2 = 0
    for i in range(len(t) - 1, 7, -1): k2 ^= t[i] << ((i - 8) * 8)
    if len(t) > 8: h2 ^= rotl(k2 * c2 & M64, 33) * c1 & M64
    for i in range(min(len(t), 8) - 1, -1, -1): k1 ^= t[i] << (i * 8)
    if t: h1 ^= rotl(k1 * c1 & M64, 31) * c2 & M64
    h1 ^= n; h2 ^= n; h1 = (h1 + h2) & M64; h2 = (h2 + h1) & M64; h1, h2 = fmix(h1), fmix(h2)
    return (h1 + h2) & M64
assert key('audio_mix_the_vault') == 0x718dc4e912037335   # verified in game (The Vault's wheel icon)

# Textures a picture may borrow: name -> (width, height, format). 0x62 = BC7. Append only (the tile palette's glyph
# indices follow this order). radio_mudclub: the icon of Mud Club, a radio station the game keeps hidden;
# vehicle_*: toggles of the vehicle controls that only special vehicles show (armed ones, tow trucks).
POOL = {'radio_mudclub': (256, 256, 0x62),
        'vehicle_weapon_minigun_off': (128, 128, 0x62), 'vehicle_weapon_rocket_off': (128, 128, 0x62),
        'vehicle_weapon_lmg_off': (128, 128, 0x62), 'vehicle_weapon_minigun': (128, 128, 0x62),
        'vehicle_weapon_rocket': (128, 128, 0x62), 'vehicle_weapon_lmg': (128, 128, 0x62),
        # the tow truck's hook / tow toggles
        'vehicle_hook': (128, 128, 0x62), 'vehicle_hook_off': (128, 128, 0x62), 'vehicle_tow': (128, 128, 0x62),
        'vehicle_tow_off': (128, 128, 0x62),
        # trailer / pick-up bed / searchlight toggles (trucks, pick-ups, police cars)
        'vehicle_trailer': (128, 128, 0x62), 'vehicle_trailer_off': (128, 128, 0x62), 'vehicle_pick_up_bed': (128, 128, 0x62),
        'vehicle_pick_up_bed_off': (128, 128, 0x62), 'vehicle_searchlight_off': (128, 128, 0x62),
        # boat anchor, lowrider suspension and the searchlight's on state (the host checks size and format before use)
        'vehicle_anchor': (128, 128, 0x62), 'vehicle_anchor_off': (128, 128, 0x62), 'vehicle_suspension': (128, 128, 0x62),
        'vehicle_suspension_off': (128, 128, 0x62), 'vehicle_searchlight': (128, 128, 0x62),
        # app icons (picture.ICONS: one per app, so two apps' icons never take the same one): the radio wheel's other
        # mix stations beside The Vault, 256 x 256 BC7 (the host's texprobe); haitian is spare. Only 256 x 256 ones
        # can be icons (framework.GLYPHS)
        'audio_mix_joh_01': (256, 256, 0x62), 'audio_mix_vyb_01': (256, 256, 0x62), 'audio_mix_haitian': (256, 256, 0x62),
        # the underglow toggle (custom cars with neons only)
        'vehicle_underglow': (128, 128, 0x62), 'vehicle_underglow_off': (128, 128, 0x62)}
# Legacy home icons (older hosts and no_owned_icons). Mud Club remains available for ordinary pictures.
ICONS = {'fruityfish': 'audio_mix_joh_01', 'mvfg': 'audio_mix_vyb_01', 'mvfg_main': 'audio_mix_haitian'}
# shared textures: every app paints the same image into them (the credits' logos), so the host lets several apps hold
# one (host.c SHARED_KEYS lists their keys); other pictures never take them
SHARED = {'x': 'vehicle_searchlight', 'github': 'vehicle_suspension_off',
          'instagram': 'vehicle_anchor', 'youtube': 'vehicle_anchor_off', 'kofi': 'vehicle_suspension',
          'back': 'vehicle_searchlight_off'}   # (look's nav-bar chevron)
# textures kept for one app (its tab icons): other apps' pictures never take them. The host refuses a texture another
# app holds, so two apps on the same textures lost their pictures to whichever registered first
# (mvfg_main: the same app for ps5-mvfg's main builds: the same tab icons; with both installed, the one that starts second
# shows its tabs without icons)
RESERVED = {'mvfg': ['vehicle_trailer', 'vehicle_trailer_off', 'vehicle_pick_up_bed', 'vehicle_pick_up_bed_off']}
RESERVED['mvfg_main'] = RESERVED['mvfg']
FMT_BC7 = 0x62

def load_rgba(path, w, h, corner=0.0, fit=False):
    """The image (a file or a PIL image) scaled to w x h RGBA: cropped to the centre square (cover), or with fit=True
    the whole image centred on transparency; corner > 0: rounded corners (radius = corner * size, alpha)."""
    from PIL import Image, ImageDraw
    im = (path if isinstance(path, Image.Image) else Image.open(path)).convert('RGBA')
    if fit:
        s = max(im.size); sq = Image.new('RGBA', (s, s), (0, 0, 0, 0)); sq.paste(im, ((s - im.width) // 2, (s - im.height) // 2)); im = sq
    s = min(im.size)
    im = im.crop(((im.width - s) // 2, (im.height - s) // 2, (im.width - s) // 2 + s, (im.height - s) // 2 + s)).resize((w, h), Image.LANCZOS)
    if corner > 0:
        k = 4; m = Image.new('L', (w * k, h * k), 0)
        ImageDraw.Draw(m).rounded_rectangle((0, 0, w * k - 1, h * k - 1), radius=int(corner * w * k), fill=255)
        a = np.minimum(np.asarray(im)[:, :, 3], np.asarray(m.resize((w, h), Image.LANCZOS)))
        px = np.asarray(im).copy(); px[:, :, 3] = a; return px
    return np.asarray(im).copy()

_W4 = np.array([0, 4, 9, 13, 17, 21, 26, 30, 34, 38, 43, 47, 51, 55, 60, 64])
def _quant(v):
    """endpoints (n, 4) float -> 7-bit c (n, 4), p-bit (n,), decoded e (n, 4): the p that gives the smaller error."""
    best = None
    for p in (0, 1):
        c = np.clip(np.floor((v - p) / 2 + 0.5), 0, 127).astype(np.int64); e = (c << 1) | p
        err = ((e - np.floor(v + 0.5)) ** 2).sum(1)
        if best is None: best = [c, np.full(len(v), p), e, err]
        else:
            m = err < best[3]
            for i, x in enumerate((c, np.full(len(v), p), e, err)): best[i] = np.where(m[:, None] if x.ndim == 2 else m, x, best[i])
    return best[0], best[1], best[2]
def bc7(rgba):
    """RGBA (h, w, 4) uint8 -> BC7 mode 6 blocks (one subset, 7-bit RGBA endpoints + p-bits, 4-bit indices), in the
    texture's tiled order (tile_order). Same method as the radio's cover.c."""
    h, w, _ = rgba.shape; bh, bw = h // 4, w // 4
    px = rgba.reshape(bh, 4, bw, 4, 4).transpose(0, 2, 1, 3, 4).reshape(-1, 16, 4).astype(np.float64)
    mean = px.mean(1); d = px - mean[:, None]; cov = np.einsum('nia,nib->nab', d, d)
    ax = np.tile(np.array([1, 1, 1, .25]), (len(px), 1))
    for _ in range(8):
        nx = np.einsum('nab,nb->na', cov, ax); m = (nx ** 2).max(1); ok = m >= 1e-6
        ax = np.where(ok[:, None], nx / np.sqrt(np.where(ok, m, 1))[:, None], ax)
    l2 = (ax ** 2).sum(1); t = np.einsum('nia,na->ni', d, ax) / np.where(l2 > 1e-6, l2, 1)[:, None]
    tmin, tmax = t.min(1), t.max(1); flat = l2 <= 1e-6; tmin[flat] = tmax[flat] = 0
    v0 = np.clip(mean + tmin[:, None] * ax, 0, 255); v1 = np.clip(mean + tmax[:, None] * ax, 0, 255)
    c0, p0, e0 = _quant(v0); c1, p1, e1 = _quant(v1)
    pal = ((64 - _W4)[None, :, None] * e0[:, None, :] + _W4[None, :, None] * e1[:, None, :] + 32) >> 6
    idx = (((px[:, :, None, :] - pal[:, None, :, :]) ** 2).sum(3)).argmin(2)
    sw = (idx[:, 0] & 8) != 0                                     # the anchor index has 3 bits: its top bit must be 0
    c0[sw], c1[sw] = c1[sw].copy(), c0[sw].copy(); p0[sw], p1[sw] = p1[sw].copy(), p0[sw].copy(); idx[sw] = 15 - idx[sw]
    out = bytearray(len(px) * 16)
    order = tile_order(bw, bh)
    for n in range(len(px)):
        v = 1 << 6; bit = 7
        for a in range(4):
            v |= int(c0[n, a]) << bit; bit += 7; v |= int(c1[n, a]) << bit; bit += 7
        v |= int(p0[n]) << bit; v |= int(p1[n]) << (bit + 1); bit += 2
        v |= int(idx[n, 0]) << bit; bit += 3
        for i in range(1, 16): v |= int(idx[n, i]) << bit; bit += 4
        o = order[n] * 16; out[o:o + 16] = v.to_bytes(16, 'little')
    return bytes(out)
def tile_order(bw, bh):
    """Block (x, y) -> its index in the texture's memory: 16 x 16-block tiles, row-major, each tiled as address bits
    y0 y1 x0 x1 y2 x2 y3 x3 (bit 0 first). Verified: 256 x 256 (The Vault's icon) and 128 x 128
    (the vehicle-weapon icons decode cleanly only this way)."""
    assert bw % 16 == 0 and bh % 16 == 0, 'textures from 64 x 64 up'
    o = []
    for y in range(bh):
        for x in range(bw):
            m = (y & 1) | (y >> 1 & 1) << 1 | (x & 1) << 2 | (x >> 1 & 1) << 3 | (y >> 2 & 1) << 4 | (x >> 2 & 1) << 5 | (y >> 3 & 1) << 6 | (x >> 3 & 1) << 7
            o.append(((y >> 4) * (bw >> 4) + (x >> 4)) << 8 | m)
    return o

def decode_bc7_mode6(blocks, bw, bh):
    """For checks: BC7 mode-6 blocks in tiled order -> RGBA (bh*4, bw*4, 4)."""
    out = np.zeros((bh * 4, bw * 4, 4), np.uint8); order = tile_order(bw, bh)
    for n in range(bw * bh):
        v = int.from_bytes(blocks[order[n] * 16:order[n] * 16 + 16], 'little'); assert v & 0x7f == 0x40
        bit = 7; c = [[0] * 4, [0] * 4]
        for a in range(4): c[0][a] = v >> bit & 127; bit += 7; c[1][a] = v >> bit & 127; bit += 7
        p = [v >> bit & 1, v >> (bit + 1) & 1]; bit += 2
        e = [[(c[j][a] << 1) | p[j] for a in range(4)] for j in range(2)]
        ids = [v >> bit & 7]; bit += 3
        for i in range(15): ids.append(v >> bit & 15); bit += 4
        y, x = divmod(n, bw)
        for i in range(16):
            wt = _W4[ids[i]]; out[y * 4 + i // 4, x * 4 + i % 4] = [((64 - wt) * e[0][a] + wt * e[1][a] + 32) >> 6 for a in range(4)]
    return out
