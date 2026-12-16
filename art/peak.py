#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 bennyshoes420 (Vice City Vapor: https://github.com/bennyshoes420/vice-city-vapor)
"""Draws the Peak Pro for Home's idle screen: art/peak.png (the device on transparency, 256 x 256) and
art/peak_light.png (where its lights are: the glass and the light ring at the base's foot, for dial.c to light in the
heat profile's colour). Outline traced off the Peak Pro picture in the Puffco app (a screen recording): a tall
cone of glass, the chamber cap on the left, the base swept on a diagonal. Run it after changes; both PNGs are
committed (art/peak_h.py turns them into build/peak.h)."""
import os
from PIL import Image, ImageDraw, ImageFilter
HERE = os.path.dirname(os.path.abspath(__file__))
S = 4; W = 256 * S; k = 0.54
def T(x, y): return ((128 + (x - 242) * k) * S, (12 + (y - 25) * k) * S)   # traced coordinates -> canvas
def PT(pts): return [T(x, y) for x, y in pts]
def box(x0, y0, x1, y1): a = T(x0, y0); b = T(x1, y1); return [a[0], a[1], b[0], b[1]]

im = Image.new('RGBA', (W, W), (0, 0, 0, 0))
light = Image.new('L', (W, W), 0)
# the glass: a cone, its right side nearly upright, a flat cut at the tip; faint, with a diamond texture
cone = [(222, 282), (334, 282), (321, 25), (287, 25)]
g = Image.new('RGBA', (W, W), (0, 0, 0, 0)); gd = ImageDraw.Draw(g)
gd.polygon(PT(cone), fill=(200, 215, 235, 80))
for j in range(12):                       # the glass's facets: two sets of diagonals
    y = 270 - j * 21
    gd.line(PT([(228 + j * 5, y), (330 - j * 1, y - 34)]), fill=(225, 235, 255, 70), width=int(1.2 * S))
    gd.line(PT([(330 - j * 1, y), (232 + j * 5, y - 34)]), fill=(225, 235, 255, 50), width=int(1.2 * S))
mask = Image.new('L', (W, W), 0); ImageDraw.Draw(mask).polygon(PT(cone), fill=255)
g.putalpha(Image.composite(g.getchannel('A'), Image.new('L', (W, W), 0), mask))
gd = ImageDraw.Draw(g)
gd.line(PT([(222, 282), (287, 25), (321, 25), (334, 282)]), fill=(235, 245, 255, 210), width=int(2.2 * S), joint='curve')
im.alpha_composite(g)
ImageDraw.Draw(light).polygon(PT(cone), fill=110)
d = ImageDraw.Draw(im)
# the base: upright on the right, swept in on the left under the cap, a foot at the bottom
base = [(150, 278), (336, 282), (338, 440), (330, 452), (186, 452), (180, 440), (178, 380), (168, 320)]
bm = Image.new('L', (W, W), 0); ImageDraw.Draw(bm).polygon(PT(base), fill=255)
bm = bm.filter(ImageFilter.GaussianBlur(2 * S)).point(lambda v: 255 if v > 128 else 0)
b = Image.new('RGBA', (W, W), (30, 30, 34, 255)); bd = ImageDraw.Draw(b)
bd.polygon(PT([(150, 278), (336, 282), (338, 420), (166, 300)]), fill=(52, 52, 58, 255))      # the swept top face, lit
bd.line(PT([(166, 300), (338, 420)]), fill=(78, 78, 86, 255), width=int(1.5 * S))             # its edge
im.paste(b, (0, 0), bm); d = ImageDraw.Draw(im)
# the chamber: a steel ring under a cap
d.rectangle(box(156, 246, 210, 278), fill=(165, 170, 178, 255))
for y in (254, 262, 270): d.line([T(156, y), T(210, y)], fill=(105, 110, 118, 255), width=S)
d.rounded_rectangle(box(150, 211, 214, 248), radius=5 * S, fill=(44, 44, 50, 255))
# the light ring at the foot
d.rounded_rectangle(box(190, 446, 330, 456), radius=2 * S, fill=(70, 70, 76, 255))
ImageDraw.Draw(light).rounded_rectangle(box(190, 446, 330, 456), radius=2 * S, fill=255)
im.resize((256, 256), Image.LANCZOS).save(os.path.join(HERE, 'peak.png'))
light.resize((256, 256), Image.LANCZOS).save(os.path.join(HERE, 'peak_light.png'))
