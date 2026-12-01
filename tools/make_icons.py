"""Makes the Windows icons (needs Pillow): res/ddcollection.ico (the collection), a pixel-art "DD"
in the menu font's style (no box art is baked into the program), and res/builder.ico from
res/builder.png (the gear)."""
import os
import sys
from PIL import Image, ImageDraw

RES = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'res')
SIZES = [(16, 16), (24, 24), (32, 32), (48, 48), (64, 64), (128, 128), (256, 256)]
D = [0b11110, 0b10001, 0b10001, 0b10001, 0b10001, 0b10001, 0b11110]  # 5x7 "D"


def icon(path, bg, fg, edge):
    n = 32  # design grid, scaled up to 256
    img = Image.new('RGBA', (n, n), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    d.rounded_rectangle([0, 0, n - 1, n - 1], radius=6, fill=bg, outline=edge)
    for k, ox in enumerate((5, 16)):
        for r, bits in enumerate(D):
            for b in range(5):
                if bits & (16 >> b):
                    x, y = ox + b * 2, 8 + r * 2
                    d.rectangle([x + 1, y + 1, x + 2, y + 2], fill=(0, 0, 0, 200))
                    d.rectangle([x, y, x + 1, y + 1], fill=fg)
    img = img.resize((256, 256), Image.NEAREST)
    img.save(path, sizes=SIZES)
    print('wrote', path, file=sys.stderr)


os.makedirs(RES, exist_ok=True)
icon(os.path.join(RES, 'ddcollection.ico'), (120, 18, 18, 255), (255, 200, 80, 255), (255, 200, 80, 255))
src = Image.open(os.path.join(RES, 'builder.png')).convert('RGBA').resize((256, 256), Image.LANCZOS)
src.save(os.path.join(RES, 'builder.ico'), sizes=SIZES)
print('wrote', os.path.join(RES, 'builder.ico'), file=sys.stderr)
