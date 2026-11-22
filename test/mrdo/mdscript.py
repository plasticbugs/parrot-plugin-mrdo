#!/usr/bin/env python3
"""mdscript.py NAME -- an input script for compare.sh and md_host: lines of
'FRAME PORT MASK', the bits pressed from that frame on (P1: 01 left, 02
down, 04 right, 08 up, 10 fire, 20 start 1, 40 start 2; P2: 40 coin 1).

  attract   nothing pressed
  game      a coin, start, then game.txt's moves (found by mdbot on the
            model, so the first round is cleared)
"""
import os, sys

def coin_start(at):
    # the kit's arcade pulses: a coin held 6 frames, start 3 frames after
    return [(at, 'p2', 0x40), (at + 6, 'p2', 0), (at + 60, 'p1', 0x20), (at + 66, 'p1', 0)]

def main():
    name = sys.argv[1] if len(sys.argv) > 1 else 'attract'
    ev = []
    if name == 'game':
        here = os.path.dirname(os.path.abspath(__file__))
        with open(os.path.join(here, 'game.txt')) as f:
            for l in f:
                p = l.split()
                if len(p) == 3 and not l.startswith('#'):
                    ev.append((int(p[0]), p[1], int(p[2], 16)))
    elif name != 'attract':
        raise SystemExit('mdscript.py: what is %s?' % name)
    for f, port, v in sorted(ev):
        print('%d %s %02X' % (f, port, v))

if __name__ == '__main__':
    main()
