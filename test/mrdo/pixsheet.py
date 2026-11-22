#!/usr/bin/env python3
"""pixsheet.py FILE.pix OUT.png FRAME... -- frames of a .pix dump side by side
(turned as MAME shows mrdo, 192 x 240 each), 5 to a row, for looking at."""
import struct, sys, zlib

def frames(name):
    d = open(name, 'rb').read()
    i = 0
    out = {}
    while i + 8 <= len(d):
        n, w, h = struct.unpack_from('<IHH', d, i)
        out[n] = (w, h, d[i + 8:i + 8 + w * h * 4])
        i += 8 + w * h * 4
    return out

def png(name, w, h, rows):
    raw = b''.join(b'\0' + bytes(r) for r in rows)
    def chunk(t, b):
        return struct.pack('>I', len(b)) + t + b + struct.pack('>I', zlib.crc32(t + b) & 0xffffffff)
    open(name, 'wb').write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0)) +
                           chunk(b'IDAT', zlib.compress(raw, 9)) + chunk(b'IEND', b''))

def main():
    fr = frames(sys.argv[1])
    want = [int(x) for x in sys.argv[3:]]
    cols = min(5, len(want))
    rows_n = (len(want) + cols - 1) // cols
    W, H, G = 192, 240, 4
    sw, sh = cols * (W + G), rows_n * (H + G)
    img = [[40, 40, 40] * sw for _ in range(sh)]
    for k, f in enumerate(want):
        w, h, px = fr[f]
        ox, oy = (k % cols) * (W + G), (k // cols) * (H + G)
        for dy in range(W if False else 240):
            for dx in range(192):
                i = ((dx) * w + (w - 1 - dy)) * 4
                img[oy + dy][3 * (ox + dx):3 * (ox + dx) + 3] = [px[i + 2], px[i + 1], px[i]]
    png(sys.argv[2], sw, sh, img)

if __name__ == '__main__':
    main()
