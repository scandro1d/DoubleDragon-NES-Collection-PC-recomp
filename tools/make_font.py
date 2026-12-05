"""Converts the pixel font (res/double-dragon-ii-the-revenge-nes.otf, needs Pillow) into
src/pixfont_data.h: one 8x8 cell per character ' '..'~' (bit 7 = leftmost column), and which
characters the font has (the program draws the rest with its built-in 5x7 font). Windows' own
font drawing gets this font's letters wrong, so it is converted here instead of at runtime."""
import os
from PIL import Image, ImageDraw, ImageFont

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
FONT = os.path.join(ROOT, 'res', 'double-dragon-ii-the-revenge-nes.otf')
OUT = os.path.join(ROOT, 'src', 'pixfont_data.h')
S = 8                    # drawn 8x larger than its pixel grid; each font pixel is an 8x8 block
font = ImageFont.truetype(FONT, 8 * S)


def cell(ch):
    im = Image.new('L', (8 * S * 2, 8 * S * 2), 0)
    ImageDraw.Draw(im).text((0, 0), ch, font=font, fill=255)
    return im


top = cell('A').getbbox()[1]          # letters sit in the rows from the top of 'A'
missing = cell('').tobytes()     # what a character the font lacks looks like
rows, have = [], []
for c in range(32, 127):
    im = cell(chr(c))
    ok = c == 32 or (im.getbbox() is not None and im.tobytes() != missing)
    bits = []
    for r in range(8):
        v = 0
        for b in range(8):
            y, x = top + r * S + S // 2, b * S + S // 2
            if ok and y < im.height and im.getpixel((x, y)) > 127:
                v |= 0x80 >> b
        bits.append(v)
    rows.append(bits)
    have.append(1 if ok else 0)

with open(OUT, 'w', newline='\n') as f:
    f.write('// Made by tools/make_font.py from res/double-dragon-ii-the-revenge-nes.otf: do not edit.\n')
    f.write('#pragma once\n#include <stdint.h>\n\n')
    f.write('static const uint8_t kPixFont[95][8] = {\n')
    for c, bits in zip(range(32, 127), rows):
        f.write('  {%s},  // %s\n' % (','.join('0x%02X' % v for v in bits), repr(chr(c))))
    f.write('};\nstatic const uint8_t kPixFontHave[95] = {%s};\n' % ','.join(map(str, have)))
print('wrote', OUT, '-', sum(have), 'characters; missing:', ''.join(chr(c) for c, h in zip(range(32, 127), have) if not h))
