#!/bin/sh
# compare.sh [frames] [script] -- the board model against MAME 0.288, frame
# by frame: both layers' RAM, sprite RAM, RAM and the Z80's registers at
# every VBLANK, every write to the two SN76489s (value and time, to the
# attosecond), every read of the protection, and every 10th frame's
# picture, over a scripted run (mdscript.py: attract, or a game). MAME
# runs headless (mame.sh). Everything goes under $TMPDIR (MD_WORK).
set -e
here=$(cd "$(dirname "$0")" && pwd)
src=$(cd "$here/../../src" && pwd)
frames=${1:-3600}
name=${2:-attract}
work=${MD_WORK:-${TMPDIR:-/tmp}/mrdo-test}
set_dir=$("$here/setup.sh")
out="$work/compare-$name"
rm -rf "${out:?}"; mkdir -p "$out"
python3 -I "$here/mdscript.py" "$name" > "$out/script.txt"
cc -O2 -Wall -I"$src" -o "$out/md_host" "$here/md_host.c" "$src/md.c" "$src/z80.c"
"$out/md_host" "$set_dir/mrdo" -frames "$frames" -script "$out/script.txt" -dump "$out/model.dump" \
    -pix "$out/model.pix" -pixevery 10 -psg "$out/model.psg" -prot "$out/model.prot"
"$here/mamerun.sh" "$set_dir" "$out" "$out/script.txt" "$frames" 10
python3 -I "$here/cmpdump.py" "$out"
