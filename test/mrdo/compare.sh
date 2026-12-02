#!/bin/sh
# compare.sh [frames] [script] -- the board model against MAME 0.288, frame
# by frame: both layers' RAM, sprite RAM, RAM and the Z80's registers at
# every VBLANK, every write to the two SN76489s (value and time, to the
# attosecond), every read of the protection, and every 10th frame's
# picture, over a scripted run (mdscript.py: attract, or a game). MAME
# runs headless (mame.sh). Everything goes under $TMPDIR (MD_WORK).
#
# MD_DSW="5e ef" sets the DIP switches (DSW1 DSW2 in hex, as MAME's ports
# read them; MAME's defaults are df ff): the model gets them with -dsw,
# MAME through a cfg file, as if set in its menu.
set -e
here=$(cd "$(dirname "$0")" && pwd)
src=$(cd "$here/../../src" && pwd)
frames=${1:-3600}
name=${2:-attract}
work=${MD_WORK:-${TMPDIR:-/tmp}/mrdo-test}
set_dir=$("$here/setup.sh")
out="$work/compare-$name${MD_DSW:+-dsw}"
rm -rf "${out:?}"; mkdir -p "$out" "$out/cfg"
python3 -I "$here/mdscript.py" "$name" > "$out/script.txt"
cc -O2 -Wall -I"$src" -o "$out/md_host" "$here/md_host.c" "$src/md.c" "$src/z80.c"
dsw=
if [ -n "${MD_DSW:-}" ]; then
    # shellcheck disable=SC2086
    set -- $MD_DSW
    a=$((0x$1)) b=$((0x$2))
    # each switch as MAME's cfg keeps a change made in its menu: mask, MAME's default, the value
    {
        echo '<?xml version="1.0"?>'
        echo '<mameconfig version="10"><system name="mrdo"><input>'
        for f in "DSW1 3 3" "DSW1 4 4" "DSW1 8 8" "DSW1 16 16" "DSW1 32 0" "DSW1 192 192" "DSW2 15 15" "DSW2 240 240"; do
            # shellcheck disable=SC2086
            set -- $f
            v=$a; [ "$1" = DSW2 ] && v=$b
            echo "<port tag=\":$1\" type=\"DIPSWITCH\" mask=\"$2\" defvalue=\"$3\" value=\"$((v & $2))\" />"
        done
        echo '</input></system></mameconfig>'
    } > "$out/cfg/mrdo.cfg"
    dsw="-dsw $MD_DSW"
fi
# shellcheck disable=SC2086
"$out/md_host" "$set_dir/mrdo" -frames "$frames" -script "$out/script.txt" -dump "$out/model.dump" \
    -pix "$out/model.pix" -pixevery 10 -psg "$out/model.psg" -prot "$out/model.prot" $dsw
"$here/mamerun.sh" "$set_dir" "$out" "$out/script.txt" "$frames" 10
python3 -I "$here/cmpdump.py" "$out"
