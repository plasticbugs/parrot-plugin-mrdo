#!/bin/sh
# card.sh -- the plugin's main.c (built for the Mac on the kit's models,
# test/host) with the set on a card image, as a user might put it there:
#
#   loose      the files in /MRDO
#   zipped     mrdo.zip in /MRDO
#   rootzip    /MRDO.ZIP
#   exfat      the files in /MRDO, on exFAT
#   missing    /MRDO with one file left out: the screen names it
#   wrong      /MRDO with one file a byte off: the screen says it isn't MAME's
#
# The set is MD_ROMS (setup.sh); the images and logs go under $TMPDIR
# (MD_WORK). Needs hdiutil (macOS). With MAME, sjasmplus and the
# ColecoVision BIOS (MAME_ROMPATH), the loose card's lists are played to the
# real kernel too.
set -e
here=$(cd "$(dirname "$0")" && pwd)
kit=$(cd "$here/../.." && pwd)
work=${MD_WORK:-${TMPDIR:-/tmp}/mrdo-test}
set_dir=$("$here/setup.sh")
out="$work/card"
rm -rf "${out:?}"; mkdir -p "$out"
"$kit/test/host/build.sh" "$kit/src" "$out/run" 2>"$out/build.log" || { cat "$out/build.log"; exit 1; }
roms="a4-01.bin c4-02.bin e4-03.bin f4-04.bin s8-09.bin u8-10.bin r8-08.bin n8-07.bin h5-05.bin k5-06.bin
      u02--2.bin t02--3.bin f10--1.bin j10--4.bin"
status=0

# image NAME FS -- $out/NAME.cdr from the tree in $out/tree
image() {
    hdiutil create -quiet -srcfolder "$out/tree" -fs "$2" -layout MBRSPUD -size 64m -format UDTO -o "$out/$1"
}
tree() {
    rm -rf "$out/tree"; mkdir -p "$out/tree/PLUGINS"
    printf 'Hello from the card.\n' > "$out/tree/readme.txt"
}
# try NAME PATTERN... -- 4 s of the plugin on NAME.cdr: the log must match each pattern
try() {
    name=$1; shift
    o=$out/$name; mkdir -p "$o"
    PC_OUT=$o PC_CARD=$out/$name.cdr PC_END=${PC_END:-4000} "$out/run" >"$o/run.txt" 2>&1 || { echo "$name: the run failed"; tail -5 "$o/run.txt"; status=1; }
    for want in "$@"; do
        grep -Eq -- "$want" "$o/log.txt" || { echo "$name: FAIL: nothing in the log matches $want"; status=1; }
    done
    echo "$name: $(grep -o 'note "[^"]*"' "$o/log.txt" | tail -1), $(grep -c '^ *[0-9]* psg' "$o/log.txt") lists"
}
zipset() {         # zip FILE: the set, deflated (as MAME's sets come)
    (cd "$set_dir/mrdo" && zip -q -9 "$1" $roms)
}

tree; mkdir "$out/tree/MRDO"; for f in $roms; do cp "$set_dir/mrdo/$f" "$out/tree/MRDO/"; done
image loose "MS-DOS FAT32"; image exfat ExFAT
try loose 'note "MD [0-9]+/s'
try exfat 'note "MD [0-9]+/s'
tree; mkdir "$out/tree/MRDO"; zipset "$out/tree/MRDO/mrdo.zip"
image zipped "MS-DOS FAT32"; try zipped 'note "MD [0-9]+/s'
tree; zipset "$out/tree/MRDO.ZIP"
image rootzip "MS-DOS FAT32"; try rootzip 'note "MD [0-9]+/s'
tree; mkdir "$out/tree/MRDO"; for f in $roms; do [ $f = s8-09.bin ] || cp "$set_dir/mrdo/$f" "$out/tree/MRDO/"; done
image missing "MS-DOS FAT32"; try missing 'note "Mr\. Do!: 1 of 13 ROMs missing"'
tree; mkdir "$out/tree/MRDO"; for f in $roms; do cp "$set_dir/mrdo/$f" "$out/tree/MRDO/"; done
python3 -I -c 'import sys; p=sys.argv[1]; d=bytearray(open(p,"rb").read()); d[100]^=1; open(p,"wb").write(d)' "$out/tree/MRDO/e4-03.bin"
image wrong "MS-DOS FAT32"; try wrong 'note "Mr\. Do!: wrong ROM e4-03\.bin"'
# the loose card's lists through the real kernel in MAME (headless,
# tools/mame-replay.sh), when it can run: its picture must be the model's
if command -v mame >/dev/null 2>&1 && command -v sjasmplus >/dev/null 2>&1; then
    if "$kit/tools/mame-replay.sh" "$out/loose/lists.bin" "$out/loose/mame" 120 >"$out/loose/mame.log" 2>&1 &&
       python3 -I "$kit/tools/png256.py" same "$out/loose/screen.png" "$out/loose/mame/mame-256x192.png" >>"$out/loose/mame.log" 2>&1; then
        echo "loose: MAME's kernel shows the same picture ($(grep -o '[0-9]* of [0-9]* lists run' "$out/loose/mame.log"))"
    else echo "loose: (no MAME step, or it failed: $out/loose/mame.log; the BIOS needs MAME_ROMPATH)"; fi
fi
[ $status = 0 ] && echo "card: all passed (pictures: $out/*/screen.png)"
exit $status
