#!/usr/bin/env python3
"""pix2png.py FILE.pix FRAME OUT.png [raw] -- one frame of a .pix dump as a PNG.

.pix files (mddump.lua's MD_PIX, md_host -pix) hold, per frame, the frame
number (u32), the width and height (u16 each) and the raw screen as B,G,R,A
bytes. The PNG is turned the way MAME shows mrdo (ROT270: 192 wide, 240
tall), unless "raw" is given.
"""
import struct, sys, zlib

def frames(name):
    d = open(name, 'rb').read()
    i = 0
    while i + 8 <= len(d):
        n, w, h = struct.unpack_from('<IHH', d, i)
        size = w * h * 4
        yield n, w, h, d[i + 8:i + 8 + size]
        i += 8 + size

def png(name, w, h, rows):
    raw = b''.join(b'\0' + bytes(r) for r in rows)
    def chunk(t, b):
        return struct.pack('>I', len(b)) + t + b + struct.pack('>I', zlib.crc32(t + b) & 0xffffffff)
    open(name, 'wb').write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0)) +
                           chunk(b'IDAT', zlib.compress(raw, 9)) + chunk(b'IEND', b''))

def main():
    want = int(sys.argv[2])
    for n, w, h, px in frames(sys.argv[1]):
        if n != want:
            continue
        def rgb(x, y):
            i = (y * w + x) * 4
            return px[i + 2], px[i + 1], px[i]
        if len(sys.argv) > 4 and sys.argv[4] == 'raw':
            png(sys.argv[3], w, h, [[c for x in range(w) for c in rgb(x, y)] for y in range(h)])
        else:   # ROT270: display x = raw y, display y = raw width - 1 - raw x
            png(sys.argv[3], h, w, [[c for dx in range(h) for c in rgb(w - 1 - dy, dx)] for dy in range(w)])
        return
    raise SystemExit('no frame %d in %s' % (want, sys.argv[1]))

if __name__ == '__main__':
    main()
