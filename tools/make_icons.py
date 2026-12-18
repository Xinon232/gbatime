#!/usr/bin/env python3
"""gbatime icons for the NDS and 3DS builds (same lettering as gbawriter and gbamp3): just the name, in the thin
square line lettering of the itch.io cover ("GBA" in blue, "TIME" in black,
cut top corners), on white.

Writes:
  graphics/icon/gbatime-icon-512.png  the master picture
  nds/icon.bmp                          32x32, 16 colours (.nds icon)
  3ds/icon.png                          48x48 (.3dsx / .cia SMDH icon)
  3ds/banner.png                        256x128 (.cia HOME Menu banner)

The small icons are drawn pixel by pixel (1 px strokes, no blur); the master
and the banner are drawn 4x larger and scaled down.
"""
from pathlib import Path
from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parents[1]
BLUE = (45, 163, 231)
INK = (13, 17, 21)
BG = (255, 255, 255)


def glyph(ch, w, h, c):
    """Polylines of one letter in a w x h box (pixel corners 0..w-1, 0..h-1);
    c is the size of the cut corners."""
    r, b, m = w - 1, h - 1, (h - 1) // 2
    return {
        'G': [[(r, 0), (c, 0), (0, c), (0, b), (r, b), (r, m), (w // 2, m)]],
        'B': [[(0, 0), (r - c, 0), (r, c), (r, m)], [(0, m), (r, m), (r, b), (0, b), (0, 0)]],
        'A': [[(0, b), (0, c), (c, 0), (r, 0), (r, b)], [(0, m), (r, m)]],
        'W': [[(0, 0), (0, b), (r, b), (r, 0)], [(w // 2, (m + 1) // 2), (w // 2, b)]],
        'R': [[(0, b), (0, 0), (r - c, 0), (r, c), (r, m), (0, m)], [(w // 2, m), (r, b)]],
        'I': [[(0, 0), (0, b)]],
        'T': [[(0, 0), (r, 0)], [(w // 2, 0), (w // 2, b)]],
        'E': [[(r, 0), (0, 0), (0, b), (r, b)], [(0, m), (r - c, m)]],
        'M': [[(0, b), (0, 0), (r, 0), (r, b)], [(w // 2, 0), (w // 2, m)]],
        'P': [[(0, b), (0, 0), (r - c, 0), (r, c), (r, m), (0, m)]],
        '3': [[(0, 0), (r - c, 0), (r, c), (r, b), (0, b)], [(c, m), (r, m)]],
        'K': [[(0, 0), (0, b)], [(r, 0), (0, m), (r, b)]],
        'L': [[(0, 0), (0, b), (r, b)]],
        'N': [[(0, b), (0, 0), (r, 0), (r, b)]],
        'V': [[(0, 0), (0, b - c), (c, b), (r - c, b), (r, b - c), (r, 0)]],
        'D': [[(0, 0), (r - c, 0), (r, c), (r, b), (0, b), (0, 0)]],
        'O': [[(c, 0), (r, 0), (r, b), (0, b), (0, c), (c, 0)]],
        '[': [[(r, 0), (0, 0), (0, b), (r, b)]],
        ']': [[(0, 0), (r, 0), (r, b), (0, b)]],
    }[ch]


def width_of(ch, w):
    return {'I': 1, '[': max(2, w // 3), ']': max(2, w // 3)}.get(ch, w)


def word_width(text, w, gap):
    return sum(width_of(ch, w) for ch in text) + gap * (len(text) - 1)


def draw_word(d, x, y, text, w, h, gap, colour, stroke=1, scale=1):
    for ch in text:
        cw = width_of(ch, w)
        for line in glyph(ch, cw, h, max(1, h // 5)):
            pts = [((x + px) * scale, (y + py) * scale) for px, py in line]
            d.line(pts, fill=colour, width=stroke)
        x += cw + gap


def square(size, w, h, gap, line_gap, w2, gap2):
    """Two lines, GBA over TIME, centred, 1 px strokes."""
    im = Image.new('RGB', (size, size), BG)
    d = ImageDraw.Draw(im)
    y = (size - (2 * h + line_gap)) // 2
    for text, colour, yy, ww, gg in (('GBA', BLUE, y, w, gap), ('TIME', INK, y + h + line_gap, w2, gap2)):
        draw_word(d, (size - word_width(text, ww, gg) + 1) // 2, yy, text, ww, h, gg, colour)
    return im


def smooth(size_w, size_h, stroke, words):
    """words: (text, colour, x, y, w, h, gap); drawn 4x larger, scaled down."""
    k = 4
    im = Image.new('RGB', (size_w * k, size_h * k), BG)
    d = ImageDraw.Draw(im)
    for text, colour, x, y, w, h, gap in words:
        draw_word(d, x, y, text, w, h, gap, colour, stroke=stroke * k, scale=k)
    return im.resize((size_w, size_h), Image.LANCZOS)


def master(size=512):
    w, h, gap, lg, w2, gap2 = 74, 60, 16, 50, 74, 16
    y = (size - (2 * h + lg)) / 2
    return smooth(size, size, 7, [
        ('GBA', BLUE, (size - word_width('GBA', w, gap)) / 2, y, w, h, gap),
        ('TIME', INK, (size - word_width('TIME', w2, gap2)) / 2, y + h + lg, w2, h, gap2)])


def banner():
    """One line, like the cover: [GBA TIME]."""
    w, h, gap, space = 16, 18, 4, 9
    parts = [('[', INK), ('GBA', BLUE), ('TIME', INK), (']', INK)]
    total = sum(word_width(t, w, gap) for t, _ in parts) + 3 * gap + space
    x, y = (256 - total) / 2, (128 - h) / 2
    words = []
    for t, col in parts:
        words.append((t, col, x, y, w, h, gap))
        x += word_width(t, w, gap) + gap + (space if t == 'GBA' else 0)
    return smooth(256, 128, 2, words)


def main():
    out = ROOT / 'graphics/icon'
    out.mkdir(parents=True, exist_ok=True)
    master().save(out / 'gbatime-icon-512.png')
    # NDS: 32x32, 16 colours, index 0 is the transparent key (unused here)
    pal = [255, 0, 255] + list(BG) + list(INK) + list(BLUE) + [0, 0, 0] * 12
    key = Image.new('P', (1, 1))
    key.putpalette(pal)
    square(32, 7, 7, 2, 4, 6, 2).quantize(palette=key, dither=Image.Dither.NONE).save(ROOT / 'nds/icon.bmp')
    (ROOT / '3ds').mkdir(exist_ok=True)
    square(48, 11, 11, 2, 6, 9, 2).save(ROOT / '3ds/icon.png')
    banner().save(ROOT / '3ds/banner.png')


if __name__ == '__main__':
    main()
