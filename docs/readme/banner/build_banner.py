"""The README banner (docs/readme/banner.jpg): python3 build_banner.py [--home H] [--apps A] [--scene S]
Sources: in-game screenshots (any 16:9 size; these are 1920x1080 copies of the PS5's 4K PNGs, phone held in hand) and
the app icon. Text: the lines below (e.g. a new platform: PLATFORMS). Fonts: Barlow (SIL OFL 1.1, OFL.txt)."""
from pathlib import Path
import argparse

import numpy as np
from PIL import Image, ImageCms, ImageDraw, ImageFilter, ImageFont, ImageOps

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
ap = argparse.ArgumentParser()
ap.add_argument("--home", default=HERE / "home.jpg")            # the store's Home page
ap.add_argument("--apps", default=HERE / "apps.jpg")            # its Apps list
ap.add_argument("--scene", default=HERE / "scene.jpg")          # the background (blurred, toned)
args = ap.parse_args()
HOME, APPS, SCENE = args.home, args.apps, args.scene
OUTPUT = HERE.parent / "banner.jpg"
TITLE, SUBTITLE = "FruitBasket", "+ FruitBasket SDK"
TAGLINE = ["An app store for", "GTA VI\u2019s iFruit phone."]
PLATFORMS = "PS5"
FOOTER = PLATFORMS + " \u00b7 Open source (GPL-3.0)"
SIZE = (1600, 800)
LANCZOS = Image.Resampling.LANCZOS


def background():
    street = Image.open(SCENE).convert("RGB")
    k = street.width / 3840                     # (crop measured on the 4K original)
    street = street.crop(tuple(round(v * k) for v in (365, 230, 3645, 1870))).resize(SIZE, LANCZOS)
    street = street.filter(ImageFilter.GaussianBlur(3.5))
    street = ImageOps.colorize(ImageOps.grayscale(street), "#342a29", "#ac8770")
    x = np.linspace(0, 1, SIZE[0])[None, :]
    y = np.linspace(0, 1, SIZE[1])[:, None]
    light = np.exp(-((x - .76) / .44) ** 2 - ((y - .40) / .91) ** 2)
    strength = (.035 + .44 * light)[:, :, None]
    base = np.array([26, 23, 25])
    pixels = np.asarray(street) * strength + base * (1 - strength)
    return Image.fromarray(pixels.astype("uint8")).convert("RGBA")


def handset(path, corners):
    # Quadrilateral is inset inside the photographed bezel to omit the hand.
    # Points follow upper left, lower left, lower right, upper right at 960px.
    original = Image.open(path).convert("RGB")
    coords = tuple(n * original.width / 960 for point in corners for n in point)
    w, h = 600, 1260
    front = original.transform((w, h), Image.Transform.QUAD, coords,
                               Image.Resampling.BICUBIC)
    mask = Image.new("L", (w, h))
    ImageDraw.Draw(mask).rounded_rectangle((0, 0, w - 1, h - 1), radius=69, fill=255)
    front.putalpha(mask)
    return front


def place_handset(canvas, image, width, angle, center):
    height = round(image.height * width / image.width)
    image = image.rotate(angle, Image.Resampling.BICUBIC, expand=True)
    image = image.resize((round(image.width * width / 600),
                          round(image.height * height / 1260)), LANCZOS)
    pos = (round(center[0] - image.width / 2), round(center[1] - image.height / 2))
    shadow = Image.new("RGBA", SIZE)
    shadow.paste((0, 0, 0, 185), (pos[0] + 2, pos[1] + 15,
                 pos[0] + 2 + image.width, pos[1] + 15 + image.height), image.getchannel("A"))
    canvas.alpha_composite(shadow.filter(ImageFilter.GaussianBlur(18)))
    canvas.alpha_composite(image, pos)


def label(draw, xy, text, size, color, weight="Regular"):
    font = ImageFont.truetype(str(HERE / f"Barlow-{weight}.ttf"), size)
    draw.text(xy, text, font=font, fill=color, anchor="lt")


banner = background()
home = handset(HOME, [(537, 133), (536, 442), (697, 444), (692, 132)])
apps = handset(APPS, [(536, 137), (532, 447), (696, 449), (688, 136)])
place_handset(banner, apps, 270, -4, (1332, 431))
place_handset(banner, home, 286, 2, (1002, 380))

icon = Image.open(ROOT / "apps/fruitbasket/icon.png").convert("RGBA").resize((94, 94), LANCZOS)
banner.alpha_composite(icon, (100, 155))
draw = ImageDraw.Draw(banner)
label(draw, (96, 275), TITLE, 110, "#fff9f3", "SemiBold")
label(draw, (101, 380), SUBTITLE, 45, "#e9ad80", "SemiBold")
for i, line in enumerate(TAGLINE): label(draw, (101, 477 + 46 * i), line, 39, "#f4eae2")
label(draw, (102, 620), FOOTER, 27, "#c5b6af")

srgb = ImageCms.ImageCmsProfile(ImageCms.createProfile("sRGB")).tobytes()
banner.convert("RGB").save(OUTPUT, quality=92, optimize=True, subsampling=0, icc_profile=srgb)
print("wrote", OUTPUT)
