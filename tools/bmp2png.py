"""bmp2png.py FILE.bmp ... : converts 24/32-bit BMPs to PNG (for viewing test output)"""
import struct, sys, zlib


def convert(src, dst):
    d = open(src, 'rb').read()
    off = struct.unpack('<I', d[10:14])[0]
    w, h = struct.unpack('<ii', d[18:26])
    bpp = struct.unpack('<H', d[28:30])[0] // 8
    flip = h > 0
    h = abs(h)
    rs = (w * bpp + 3) // 4 * 4
    raw = bytearray()
    for y in range(h):
        sy = h - 1 - y if flip else y
        row = d[off + sy * rs: off + sy * rs + w * bpp]
        raw.append(0)
        for x in range(w):
            b, g, r = row[x * bpp:x * bpp + 3]
            raw += bytes((r, g, b))

    def ch(t, c):
        return struct.pack('>I', len(c)) + t + c + struct.pack('>I', zlib.crc32(t + c) & 0xffffffff)
    open(dst, 'wb').write(b'\x89PNG\r\n\x1a\n' + ch(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0)) +
                          ch(b'IDAT', zlib.compress(bytes(raw))) + ch(b'IEND', b''))


for a in sys.argv[1:]:
    convert(a, a[:-4] + '.png')
