#!/usr/bin/env python3
"""Draws what the HOME Menu shows for the port: icon.png and the banner's sound, jingle.wav; also banner.png, a flat picture
of the logo for other places. The logo that the HOME Menu itself shows is modelled in 3D by model_banner.py.

Everything is drawn and computed here from shapes, a free font (DejaVu Sans) and notes. No file of the game is
opened, and nothing is copied from it. Needs Pillow. The results are kept in platform/3ds, so a build does not run this.
"""
import math
import pathlib
import struct
import sys
import wave

from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont

OUT = pathlib.Path(sys.argv[1]) if len(sys.argv) > 1 else pathlib.Path(__file__).parent.parent / 'platform/3ds'
FONT = '/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf'
DARK, INK, GOLD = (4, 34, 14), (92, 40, 8), (250, 186, 44)


def hexagon(x, y, r):
    return [(x + r * math.cos(math.radians(60 * i)), y + r * math.sin(math.radians(60 * i))) for i in range(6)]


def medal(d, c, m, s):
    """A six-sided medal with a stag beetle around (c, m); one pixel of the icon is s wide."""
    d.polygon(hexagon(c, m + s, 21 * s), fill=DARK)
    d.polygon(hexagon(c, m, 21 * s), fill=(120, 66, 6))
    d.polygon(hexagon(c, m, 19.4 * s), fill=(255, 214, 74))
    d.polygon(hexagon(c, m, 16 * s), fill=(196, 120, 16))
    d.polygon(hexagon(c, m, 14.6 * s), fill=GOLD)
    d.ellipse((c - 5 * s, m - s, c + 5 * s, m + 11 * s), fill=INK)
    d.ellipse((c - 4 * s, m - 5 * s, c + 4 * s, m + s), fill=INK)
    for k in (-1, 1):
        jaw = [(2, -4), (5.2, -7.5), (4.2, -11), (1.4, -12)]
        d.line([(c + k * x * s, m + y * s) for x, y in jaw], fill=INK, width=int(1.7 * s), joint='curve')
        d.line([(c + k * 4.9 * s, m - 8 * s), (c + k * 2.6 * s, m - 8.2 * s)], fill=INK, width=int(1.2 * s))
        for y0, x1, y1 in ((1, 9, -1.5), (5, 10, 5.5), (8, 8.6, 11)):
            d.line([(c + k * 4 * s, m + y0 * s), (c + k * x1 * s, m + y1 * s)], fill=INK, width=int(1.2 * s))
    d.line([(c, m + 0.5 * s), (c, m + 10.5 * s)], fill=GOLD, width=int(0.8 * s))


def honeycomb(d, w, h, r):
    for row in range(-1, int(h / r) + 1):
        for col in range(-1, int(w / r) + 1):
            d.polygon(hexagon(col * r * 1.5, (row + (col & 1) * 0.5) * r * math.sqrt(3), r * 0.93), fill=(16, 98, 46))


def icon():
    s, n = 8, 48 * 8
    im = Image.new('RGB', (n, n), (10, 74, 34))
    d = ImageDraw.Draw(im)
    honeycomb(d, n, n, 6 * s)
    medal(d, n / 2, n / 2, s)
    return im.resize((48, 48), Image.LANCZOS)


def lettering(size, text, height, top, bottom, lean=0.16):
    """Text with an upright colour gradient, leaning to the right."""
    font = ImageFont.truetype(FONT, height)
    x0, y0, x1, y1 = font.getbbox(text)
    w, h = x1 - x0, y1 - y0
    mask = Image.new('L', (w + int(lean * h) + 2, h))
    ImageDraw.Draw(mask).text((-x0, -y0), text, fill=255, font=font)
    mask = mask.transform(mask.size, Image.AFFINE, (1, lean, -lean * h, 0, 1, 0), Image.BICUBIC)
    colours = Image.new('RGB', (1, h))
    for y in range(h):
        colours.putpixel((0, y), tuple(int(a + (b - a) * y / h) for a, b in zip(top, bottom)))
    scale = size / mask.width
    big = (size, int(mask.height * scale))
    return colours.resize(mask.size).resize(big, Image.LANCZOS), mask.resize(big, Image.LANCZOS)


def banner():
    s = 4  # drawn four times as large
    w, h = 256 * s, 128 * s
    im = Image.new('RGBA', (w, h))
    plate = Image.new('L', (w, h))
    ImageDraw.Draw(plate).rounded_rectangle((26 * s, 30 * s, 250 * s, 98 * s), 14 * s, fill=255)
    rim = plate.filter(ImageFilter.MaxFilter(4 * s + 1))
    shade = ImageChops.offset(rim, 0, 2 * s)
    im.paste((*DARK, 255), mask=shade)
    im.paste((255, 214, 74, 255), mask=rim)
    im.paste((120, 66, 6, 255), mask=plate.filter(ImageFilter.MaxFilter(2 * s + 1)))
    comb = Image.new('RGB', (w, h), (10, 74, 34))
    honeycomb(ImageDraw.Draw(comb), w, h, 11 * s)
    im.paste(comb, mask=plate)
    for text, width, height, x, y, top, bottom in (
            ('MEDABOTS', 138, 30, 103, 40, (255, 250, 210), GOLD),
            ('ROKUSHO & METABEE', 142, 18, 101, 72, (255, 255, 255), (168, 214, 236))):
        colour, mask = lettering(width * s, text, height * s, top, bottom)
        full = Image.new('L', (w, h))
        full.paste(mask, (x * s, y * s))
        im.paste((*DARK, 255), mask=ImageChops.offset(full.filter(ImageFilter.MaxFilter(4 * s + 1)), 0, s))
        im.paste(colour.convert('RGBA'), (x * s, y * s), mask)
    medal(ImageDraw.Draw(im), 53 * s, 63 * s, int(2.45 * s))
    return im.resize((256, 128), Image.LANCZOS)


def jingle(path):
    """Two seconds: a rising run of plucked notes and a chord."""
    rate, length = 32000, 2.4
    left, right = ([0.0] * int(rate * length) for _ in range(2))
    run = [(0.09 * i, n, 0.45, 0.20) for i, n in enumerate((62, 69, 74, 78, 81))]
    chord = [(0.50, n, 1.7, 0.16) for n in (50, 62, 69, 74, 78, 86)]
    for start, note, ring, loud in run + chord:
        f = 440 * 2 ** ((note - 69) / 12)
        for side, buffer in enumerate((left, right)):
            tune = f * (1 + (side - 0.5) * 0.004)
            for i in range(int(rate * min(ring * 1.4, length - start - 0.02))):
                t = i / rate
                level = loud * min(1, t / 0.004) * math.exp(-4.2 * t / ring)
                a = 2 * math.pi * tune * t
                buffer[int(start * rate) + i] += level * (math.sin(a) + 0.35 * math.sin(2 * a) * math.exp(-6 * t)
                                                          + 0.2 * math.sin(3 * a) * math.exp(-9 * t))
    n = len(left)
    peak = max(max(map(abs, left)), max(map(abs, right)))
    with wave.open(str(path), 'wb') as f:
        f.setnchannels(2)
        f.setsampwidth(2)
        f.setframerate(rate)
        fade = [min(1, (n - 1 - i) / (0.25 * rate)) * 0.7 * 32767 / peak for i in range(n)]
        f.writeframes(b''.join(struct.pack('<hh', int(l * k), int(r * k)) for l, r, k in zip(left, right, fade)))


if __name__ == '__main__':
    OUT.mkdir(parents=True, exist_ok=True)
    icon().save(OUT / 'icon.png')
    banner().save(OUT / 'banner.png')
    jingle(OUT / 'jingle.wav')
