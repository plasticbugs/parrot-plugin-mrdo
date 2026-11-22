#!/bin/sh
# setup.sh -- the tests' copy of the set: MD_ROMS (a folder of MAME's mrdo
# files, or mrdo.zip; default ~/Downloads/mrdo) checked by MAME
# (-verifyroms, headless through mame.sh), then copied into a new empty
# folder under $TMPDIR, whose path is printed: SET/mrdo/ holds the files
# for MAME (its rompath is SET) and for md_host. The set is only ever read
# as data.
#
# MAME 0.288 wants the PAL as u001_pal16r6cn.j2 (260 bytes). Older sets
# have j2-u001.bin (279 bytes, another dump of the same chip); MAME runs
# with that under the new name and says its length is wrong. The PAL isn't
# emulated (mrdo.cpp reads ROM[HL] instead), so only it may be wrong.
set -e
here=$(cd "$(dirname "$0")" && pwd)
roms=${MD_ROMS:-$HOME/Downloads/mrdo}
[ -e "$roms" ] || { echo "setup.sh: no $roms (set MD_ROMS to MAME's mrdo set)" >&2; exit 2; }
work=${MD_WORK:-${TMPDIR:-/tmp}/mrdo-test}
mkdir -p "$work"
set_dir=$(mktemp -d "$work/set.XXXXXX")
mkdir "$set_dir/mrdo"
if [ -d "$roms" ]; then cp "$roms"/* "$set_dir/mrdo/"; else unzip -q -j -o "$roms" -d "$set_dir/mrdo"; fi
[ -f "$set_dir/mrdo/u001_pal16r6cn.j2" ] || { [ -f "$set_dir/mrdo/j2-u001.bin" ] && cp "$set_dir/mrdo/j2-u001.bin" "$set_dir/mrdo/u001_pal16r6cn.j2"; } || true
MAME_SECONDS=30 "$here/mame.sh" mrdo -verifyroms -rompath "$set_dir" >"$work/verify.log" 2>&1 || true
# every file but the PAL as MAME wants it
bad=$(grep -i "incorrect\|not found\|no good dump" "$work/verify.log" | grep -v "u001_pal16r6cn" || true)
[ -z "$bad" ] && grep -q "romset mrdo" "$work/verify.log" || { cat "$work/verify.log" >&2; echo "setup.sh: MAME found the set wrong" >&2; exit 1; }
for f in a4-01.bin c4-02.bin e4-03.bin f4-04.bin s8-09.bin u8-10.bin r8-08.bin n8-07.bin h5-05.bin k5-06.bin \
         u02--2.bin t02--3.bin f10--1.bin; do
    [ -f "$set_dir/mrdo/$f" ] || { echo "setup.sh: $f isn't in $roms" >&2; exit 1; }
done
echo "$set_dir"
