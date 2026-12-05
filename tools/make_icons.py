"""Makes the Windows icons (needs Pillow) from the pictures in res/: res/ddcollection.ico (the
collection's exe and window) from res/ddcollection.png, res/builder.ico from res/builder.png."""
import os
import sys
from PIL import Image

RES = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'res')
SIZES = [(16, 16), (24, 24), (32, 32), (48, 48), (64, 64), (128, 128), (256, 256)]

for name in ('ddcollection', 'builder'):
    src = Image.open(os.path.join(RES, name + '.png')).convert('RGBA').resize((256, 256), Image.LANCZOS)
    src.save(os.path.join(RES, name + '.ico'), sizes=SIZES)
    print('wrote', os.path.join(RES, name + '.ico'), file=sys.stderr)
