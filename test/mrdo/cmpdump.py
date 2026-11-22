#!/usr/bin/env python3
"""cmpdump.py OUTDIR -- compare md_host's and MAME's frames, SN76489 writes,
protection reads and pictures (model.* against mame.* in OUTDIR).

Prints how many frames matched in each part and the first frame and
address where any part differs. Exits 1 if anything differs.
"""
import os, struct, sys

PARTS = [('back layer RAM', 0x800), ('front layer RAM', 0x800), ('sprite RAM', 0x100), ('RAM E000-EFFF', 0x1000),
         ('Z80 registers', 26 + 6)]
REC = 8 + sum(n for _, n in PARTS)

def frames(name):
    d = open(name, 'rb').read()
    for i in range(0, len(d) - REC + 1, REC):
        assert d[i:i + 4] == b'MDFR', 'bad record at %d' % i
        yield int.from_bytes(d[i + 4:i + 8], 'little'), d[i + 8:i + REC]

def pix(name):
    d = open(name, 'rb').read()
    i = 0
    out = {}
    while i + 8 <= len(d):
        n, w, h = struct.unpack_from('<IHH', d, i)
        out[n] = (w, h, d[i + 8:i + 8 + w * h * 4])
        i += 8 + w * h * 4
    return out

def lines(name):
    with open(name) as f:
        return [l.split() for l in f if l.strip()]

def main():
    out = sys.argv[1]
    a, b = dict(frames(os.path.join(out, 'mame.dump'))), dict(frames(os.path.join(out, 'model.dump')))
    common = sorted(set(a) & set(b))
    if not common:
        print('no frames to compare (see mame.log)'); return 1
    print('frames compared: %d (%d..%d)' % (len(common), common[0], common[-1]))
    bad = 0
    off = 0
    for name, n in PARTS:
        diff = [f for f in common if a[f][off:off + n] != b[f][off:off + n]]
        line = '  %-18s %d/%d frames identical' % (name, len(common) - len(diff), len(common))
        if diff:
            f = diff[0]
            x, y = a[f][off:off + n], b[f][off:off + n]
            j = next(k for k in range(n) if x[k] != y[k])
            line += ', first difference frame %d offset %04X (%02X vs %02X)' % (f, j, x[j], y[j])
            bad += 1
        print(line)
        off += n
    for what, name in (('SN76489 writes', 'psg'), ('protection reads', 'prot')):
        pa, pb = os.path.join(out, 'mame.' + name), os.path.join(out, 'model.' + name)
        if not (os.path.exists(pa) and os.path.exists(pb)):
            continue
        x, y = lines(pa), lines(pb)
        if name == 'psg':       # (MAME's last frame may have run on past the model's)
            last = max(int(l[2]) * 10**18 + int(l[3]) for l in y) if y else 0
            x = [l for l in x if int(l[2]) * 10**18 + int(l[3]) <= last]
        else:
            last = common[-1]
            x = [l for l in x if int(l[0]) < last]
            y = [l for l in y if int(l[0]) < last]
        n = min(len(x), len(y))
        k = next((i for i in range(n) if x[i] != y[i]), None)
        if k is None and len(x) == len(y):
            print('  %-18s %d the same, values and times to the attosecond' % (what, n))
        else:
            k = n if k is None else k
            print('  %-18s differ at %d of %d/%d: MAME %s, model %s' % (what, k, len(x), len(y),
                  ' '.join(x[k]) if k < len(x) else '-', ' '.join(y[k]) if k < len(y) else '-'))
            bad += 1
    pa, pb = os.path.join(out, 'mame.pix'), os.path.join(out, 'model.pix')
    if os.path.exists(pa) and os.path.exists(pb):
        pa, pb = pix(pa), pix(pb)
        both = sorted(set(pa) & set(pb))
        same = 0
        first = None
        for f in both:
            if pa[f] == pb[f]:
                same += 1
            elif first is None:
                w, h, x = pa[f]
                y = pb[f][2]
                if (w, h) != pb[f][:2]:
                    first = '%d: sizes %dx%d vs %dx%d' % (f, w, h, pb[f][0], pb[f][1])
                else:
                    k = next(k for k in range(len(x)) if x[k] != y[k]) // 4
                    first = '%d at raw x=%d y=%d' % (f, k % w, k // w)
        print('  %-18s %d/%d pictures identical%s' % ('picture', same, len(both),
              '' if first is None else ', first difference frame ' + first))
        if same != len(both) or not both:
            bad += 1
    return 1 if bad else 0

if __name__ == '__main__':
    sys.exit(main())
