#!/bin/sh
# test/run.sh -- everything about the kit that a Mac can check.
#
#   test/run.sh [example ...]      default: the template's plugin and every example
#
# For each plugin:
#   1. its own main.c is built for the Mac and run against models of the
#      console, the card, the pads and the PSRAM (test/host/host.c), with a
#      script of inputs; what it showed, played, sent and wrote is checked
#   2. the lists it sent the console are played to the SDK's real Z80
#      kernel in headless MAME (tools/mame-replay.sh), and MAME's picture
#      must be the model's, pixel for pixel
# and for the card examples, on FAT16, FAT32 and exFAT images made by
# hdiutil, macOS's own fsck and a mount afterwards.
#
# Output in $TMPDIR/parrotcart-test (pictures: */screen.png).
# NO_MAME=1 skips step 2. Step 2 needs mame, sjasmplus and the ColecoVision
# BIOS, coleco.zip (MAME's name for it), which the kit doesn't have. Put
# coleco.zip in a folder of your own and name that folder in MAME_ROMPATH:
#   MAME_ROMPATH=$HOME/mame/roms test/run.sh
# or put it where MAME already looks: the rompath in its mame.ini, or with
# no mame.ini, a roms folder in the folder you run this from. Without it,
# step 2 is skipped and the script says why.
# What this can't check is the cart itself: USB, the real card, the PSRAM
# chip, timing on the bus. docs/testing.md has the console test plan.
set -e
kit=$(cd "$(dirname "$0")/.." && pwd)
out=${TMPDIR:-/tmp}/parrotcart-test
mkdir -p "$out"
status=0
have_mame=1
[ -n "$NO_MAME" ] && have_mame=0
command -v mame >/dev/null 2>&1 && command -v sjasmplus >/dev/null 2>&1 || have_mame=0
[ $have_mame = 1 ] || echo "(no MAME step: NO_MAME is set, or mame or sjasmplus isn't installed)"
# is the BIOS where MAME looks? (asked headless, as tools/mame-replay.sh runs MAME)
if [ $have_mame = 1 ] && ! SDL_VIDEODRIVER=dummy mame -verifyroms coleco ${MAME_ROMPATH:+-rompath "$MAME_ROMPATH"} \
        -video none -videodriver dummy -window -nomaximize -sound none \
        -nothrottle -skip_gameinfo -seconds_to_run 10 >/dev/null 2>&1; then
    have_mame=0
    echo "(no MAME step: MAME can't find the ColecoVision BIOS, coleco.zip, which isn't in the kit."
    echo " Put it in a folder and run MAME_ROMPATH=/path/to/that/folder test/run.sh, or put it in"
    echo " MAME's own rompath. docs/testing.md has more.)"
fi

# run NAME DIR -- with PC_* in the environment; then the log must match each
# remaining argument (a grep -E pattern). (sh keeps a function's PC_*=...
# after it returns: they are cleared, so one run's script isn't the next's.)
run() {
    run_one "$@"
    unset PC_SCRIPT PC_END PC_CARD PC_OPEN PC_ID PC_NO_PSRAM PC_NO_LAUNCH PC_NEED0 PC_NEED1 PC_NEED2 PC_NEED3
}
run_one() {
    name=$1; dir=$2; shift 2
    o=$out/$name
    rm -rf "$o"; mkdir -p "$o"
    printf '%s\n' "$name"
    [ -d "$dir" ] || { echo "  (not here: $dir)"; return 0; }
    if ! "$kit/test/host/build.sh" "$dir" "$o/run" 2>"$o/build.log"; then
        echo "  the Mac build FAILED:"; sed 's/^/    /' "$o/build.log" | head -20; status=1
        unset PC_SCRIPT PC_OPEN PC_CARD PC_NO_PSRAM PC_END PC_NEED0 PC_NEED1 PC_NEED2 PC_NEED3; return 0
    fi
    if grep -v '^ld: warning' "$o/build.log" | grep -q 'warning:'; then echo "  FAIL: warnings:"; grep 'warning:' "$o/build.log" | sed 's/^/    /' | head; status=1; fi
    PC_OUT=$o "$o/run" || status=1
    # (sh keeps a function's VAR=value prefixes set after it: not into the next run)
    unset PC_SCRIPT PC_OPEN PC_CARD PC_NO_PSRAM PC_END PC_NEED0 PC_NEED1 PC_NEED2 PC_NEED3
    for want in "$@"; do
        grep -Eq -- "$want" "$o/log.txt" || { echo "  FAIL: nothing in $o/log.txt matches: $want"; status=1; }
    done
    python3 -I "$kit/tools/png256.py" check "$o/screen.png" >/dev/null || { echo "  FAIL: screen.png isn't a 256x192 screenshot"; status=1; }
    if [ $have_mame = 1 ]; then
        if "$kit/tools/mame-replay.sh" "$o/lists.bin" "$o" 120 >"$o/mame.log" 2>&1 &&
           python3 -I "$kit/tools/png256.py" same "$o/screen.png" "$o/mame-256x192.png" >>"$o/mame.log" 2>&1; then
            echo "  MAME: the real kernel shows the same picture ($(grep -o '[0-9]* of [0-9]* lists run' "$o/mame.log"))"
            if grep -q 'longer than their TV frame' "$o/mame.log" && ! grep -q 'replay: 0 lists took longer' "$o/mame.log"; then
                echo "  FAIL in MAME: $(grep 'longer than' "$o/mame.log")"; status=1
            fi
        else
            echo "  FAIL in MAME:"; tail -3 "$o/mame.log" | sed 's/^/    /'; status=1
        fi
    fi
}

wanted() { [ -z "$ONLY" ] && return 0; case " $ONLY " in *" $1 "*) return 0 ;; esac; return 1; }
ONLY="$*"

# a card image: FILESYSTEM:LAYOUT:NAME -> $out/card-NAME.cdr, from a small
# tree, with more folders if asked (card SPEC /FOLDER ...)
card() {
    fsname=${1%%:*}; rest=${1#*:}; layout=${rest%%:*}; cname=${rest#*:}
    shift
    tree=$out/tree
    rm -rf "$tree" "$out/card-$cname.cdr"
    mkdir -p "$tree/NOTES" "$tree/PLUGINS"
    for d in "$@"; do mkdir -p "$tree$d"; done
    printf 'Hello from the card.\nThis is the first file.\n' > "$tree/A first file.txt"
    i=1; : > "$tree/NOTES/Long story.txt"
    while [ $i -le 60 ]; do echo "Line $i of a story long enough to scroll, and to wrap around the screen's 30 columns." >> "$tree/NOTES/Long story.txt"; i=$((i + 1)); done
    # (tools/mkcard.sh: hdiutil on a Mac; mkfs.fat and mcopy on Linux, FAT16 and FAT32 in an MBR)
    case $fsname in "MS-DOS FAT16") fs=fat16 ;; "MS-DOS FAT32") fs=fat32 ;; *) fs=exfat ;; esac
    case $layout in GPT*) lay=gpt ;; *) lay=mbr ;; esac
    "$kit/tools/mkcard.sh" "$tree" "$out/card-$cname.cdr" $fs $lay
}

# hdiutil detach, again with -force if the disk is busy (Spotlight, or
# another test's attach at the same moment)
detach() { hdiutil detach -quiet "$1" 2>/dev/null || { sleep 1; hdiutil detach -quiet -force "$1"; }; }

# macOS's opinion of an image the plugin wrote to: fsck, then the save
# file's bytes: 512 of them, starting with MAGIC, a run count at byte 8
# (card_check NAME FS RUNS [/PATH/OF.SAV MAGIC]: /SDCARD.SAV and PCSAVE1)
card_check() {
    cname=$1; fs=$2; runs=$3; save=${4:-/SDCARD.SAV}; magic=${5:-PCSAVE1}
    img=$out/card-$cname.cdr
    dev=$(hdiutil attach -nomount -readonly "$img" | awk '$1 ~ /s[0-9]+$/ {d = $1} END {print d}')
    whole=${dev%s*}
    case $fs in ExFAT) fsck_exfat -n "$dev" >"$out/fsck-$cname.log" 2>&1 || { echo "  FAIL: fsck_exfat"; status=1; } ;;
                *) fsck_msdos -n "$dev" >"$out/fsck-$cname.log" 2>&1 || { echo "  FAIL: fsck_msdos"; status=1; } ;; esac
    detach "$whole"
    mnt=$out/mnt-$cname
    mkdir -p "$mnt"
    hdiutil attach -quiet -readonly -nobrowse -mountpoint "$mnt" "$img"
    got=$(python3 -I -c 'import struct,sys; d=open(sys.argv[1],"rb").read(); print(len(d), d[:len(sys.argv[2])].decode(), struct.unpack_from("<I", d, 8)[0])' "$mnt$save" "$magic" 2>&1) || true
    detach "$mnt"
    if [ "$got" = "512 $magic $runs" ]; then echo "  macOS: fsck clean, $save is 512 bytes, run $runs"
    else echo "  FAIL: $save on the Mac: $got (wanted run $runs)"; status=1; fi
}

# ---- the plugin in src/ (tools/new-plugin.py rewrites this part) ----
# (the kit has no ROMs: the plugin must say they're missing, and keep
# serving the console; test/mrdo/card.sh tries it with them, on the card)
if wanted mr-do; then
    card "MS-DOS FAT32:MBRSPUD:mrdo" /MRDO
    PC_CARD=$out/card-mrdo.cdr PC_END=3000 PC_SCRIPT="500:joy=up+fire 900:joy= 1200:key=5 1500:key=" \
        run mr-do "$kit/src" 'note "Mr\. Do!: 13 of 13 ROMs missing"' 'back to the menu' 'psg 9F BF DF FF'
fi
if wanted mr-do-usb; then
    PC_END=4000 PC_SCRIPT="2000:pad=south+l 2100:lstick=1500,-900 2400:pad=east+up 3800:snap=usb" \
        run mr-do-usb "$kit/src" 'usb: the port is a host' 'note "Mr\. Do!: no card"' 'back to the menu'
fi
# The set the menu found (firmware 1.11, PC_NEED0) when it isn't Mr. Do!'s:
# the screen says which files are missing, and the menu is told it was
# the wrong one (cvsd_need_bad), so it asks for another next time
if wanted mr-do-wrong; then
    rm -rf "$out/tree-wrong"; mkdir -p "$out/tree-wrong/MAME"
    python3 -I -c 'import sys, zipfile; zipfile.ZipFile(sys.argv[1], "w").writestr("readme.txt", "not a ROM")' "$out/tree-wrong/MAME/mrdo.zip"
    "$kit/tools/mkcard.sh" "$out/tree-wrong" "$out/card-wrong.cdr" fat32 >/dev/null
    PC_CARD=$out/card-wrong.cdr PC_NEED0=/MAME/mrdo.zip PC_END=2000 \
        run mr-do-wrong "$kit/src" 'note "Mr\. Do!: [0-9]+ of 13 ROMs missing' 'cvsd_need_bad\(0\): /MAME/mrdo.zip'
fi
# With MRDO_ZIP=mrdo.zip (the user's own set): the set where the menu
# found it, in a folder of the user's own
if wanted mr-do-need; then
  if [ -z "${MRDO_ZIP:-}" ]; then echo "mr-do-need: no MRDO_ZIP, left out"; else
    rm -rf "$out/tree-need"; mkdir -p "$out/tree-need/MAME/roms"
    cp "$MRDO_ZIP" "$out/tree-need/MAME/roms/mrdo.zip"
    "$kit/tools/mkcard.sh" "$out/tree-need" "$out/card-need.cdr" fat32 >/dev/null
    PC_CARD=$out/card-need.cdr PC_NEED0=/MAME/roms/mrdo.zip PC_END=3000 \
        run mr-do-need "$kit/src" 'note "MD [0-9]+/s'
  fi
fi
# With MRDO_ZIP: the settings page (keypad 3, lib/dips). The plugin only
# writes into mrdo.dip, which firmware 1.14's menu makes (16 zeros) beside
# the set (USES dips; DIPS_NO_CREATE). The game reads its switches as it
# runs (DIPS_LIVE): a change takes with no restart. The lives are counted
# in the picture's left margin: the spare Mr. Dos, 2 for 3 lives, 4 for 5.
#   mr-do-dips        the menu's file: the page opened in the attract mode
#                     shows MAME's defaults, lives set to 5, closed with 3:
#                     the file has them, fsck is clean, and the next game
#                     has 5 lives
#   mr-do-dips-kept   the same card again, the page left shut: 5 lives
#   mr-do-dips-none   a card with no mrdo.dip, the page never opened: no
#                     file made, 3 lives
#   mr-do-dips-menu   the menu's file, the page never opened: MAME's
#                     defaults (3 lives), the file left as it was
#   mr-do-dips-old    no file (an older menu): lives set to 5, closed with
#                     fire: 5 lives in the next game, no file made, and the
#                     page says the settings aren't kept
lives_icons() {     # the spare lives in a snapshot's left margin
    python3 -I -c 'import sys; sys.path.insert(0, sys.argv[1]); import png256
w, h, rows = png256.read(sys.argv[2])
n = 0
for y0 in range(84, 180, 16):
    for x0 in (10, 24):
        n += sum(rows[y][x] != (0, 0, 0) for y in range(y0, y0 + 14) for x in range(x0, x0 + 14)) > 20
print(n)' "$kit/tools" "$1"
}
dip_bytes() {       # mrdo.dip's bytes in /ARCADE on a card image (none: "none")
    mnt=$out/mnt-dips; mkdir -p "$mnt"
    hdiutil attach -quiet -readonly -nobrowse -mountpoint "$mnt" "$1"
    if [ -e "$mnt/ARCADE/mrdo.dip" ]; then echo "$(wc -c < "$mnt/ARCADE/mrdo.dip" | tr -d ' ') $(od -An -tx1 "$mnt/ARCADE/mrdo.dip" | tr -d ' \n')"
    else echo none; fi
    detach "$mnt"
}
card_fsck() {       # macOS's fsck_msdos of a card image the plugin wrote to
    dev=$(hdiutil attach -nomount -readonly "$1" | awk '$1 ~ /s[0-9]+$/ {d = $1} END {print d}')
    if fsck_msdos -n "$dev" >"$1.fsck.log" 2>&1; then echo "  macOS: fsck clean"; else echo "  FAIL: fsck_msdos"; status=1; fi
    detach "${dev%s*}"
}
want_lives() {      # want_lives RUN SNAP N
    got=$(lives_icons "$out/$1/$2.png")
    if [ "$got" = "$3" ]; then echo "  the game: $3 spare lives in the margin ($2.png)"
    else echo "  FAIL: $got spare lives in $out/$1/$2.png, not $3"; status=1; fi
}
want_dip() {        # want_dip CARD WHAT BYTES
    got=$(dip_bytes "$1")
    case $got in "$3") echo "  macOS: mrdo.dip $2: $got" ;; *) echo "  FAIL: mrdo.dip is $got, not $3 ($2)"; status=1 ;; esac
}
if wanted mr-do-dips; then
  if [ -z "${MRDO_ZIP:-}" ]; then echo "mr-do-dips: no MRDO_ZIP, left out"; else
    zeros="16 $(printf '%032d' 0)"
    five="16 4449505301025fff000000000000002a"     # DIPS, 1, 2 ports, DSW1 5f (5 lives), DSW2 ff, the check
    for t in menu none; do
        rm -rf "$out/tree-dips-$t"; mkdir -p "$out/tree-dips-$t/ARCADE" "$out/tree-dips-$t/PLUGINS/ARCADE"
        cp "$MRDO_ZIP" "$out/tree-dips-$t/ARCADE/mrdo.zip"
    done
    head -c 16 /dev/zero > "$out/tree-dips-menu/ARCADE/mrdo.dip"
    "$kit/tools/mkcard.sh" "$out/tree-dips-menu" "$out/card-dips.cdr" fat32 mbr >/dev/null
    cp "$out/card-dips.cdr" "$out/card-dips-menu.cdr"
    "$kit/tools/mkcard.sh" "$out/tree-dips-none" "$out/card-dips-none.cdr" fat32 mbr >/dev/null
    cp "$out/card-dips-none.cdr" "$out/card-dips-old.cdr"
    # (host.c takes a script on one line)
    page="3000:key=3 3100:key= 3500:snap=page 3600:joy=down 3700:joy= 3800:joy=down 3900:joy= 4000:joy=down"
    page="$page 4100:joy= 4200:joy=right 4300:joy= 4400:joy=right 4500:joy= 4800:snap=changed"
    game="7000:key=* 7150:key= 8000:key=1 8150:key= 11000:snap=lives"
    PC_CARD=$out/card-dips.cdr PC_NEED0=/ARCADE/mrdo.zip PC_END=12000 \
        PC_SCRIPT="$page 5000:key=3 5100:key= 5500:snap=back $game" \
        run mr-do-dips "$kit/src" 'note "MD [0-9]+/s 0L'
    want_dip "$out/card-dips.cdr" "has 5 lives" "$five"
    card_fsck "$out/card-dips.cdr"
    want_lives mr-do-dips lives 4
    PC_CARD=$out/card-dips.cdr PC_NEED0=/ARCADE/mrdo.zip PC_END=9000 \
        PC_SCRIPT="4000:key=* 4150:key= 5000:key=1 5150:key= 8000:snap=lives" \
        run mr-do-dips-kept "$kit/src" 'note "MD [0-9]+/s'
    want_lives mr-do-dips-kept lives 4
    want_dip "$out/card-dips.cdr" "still has 5 lives" "$five"
    PC_CARD=$out/card-dips-none.cdr PC_NEED0=/ARCADE/mrdo.zip PC_END=9000 \
        PC_SCRIPT="4000:key=* 4150:key= 5000:key=1 5150:key= 8000:snap=lives" \
        run mr-do-dips-none "$kit/src" 'note "MD [0-9]+/s'
    want_lives mr-do-dips-none lives 2
    want_dip "$out/card-dips-none.cdr" "not made" none
    PC_CARD=$out/card-dips-menu.cdr PC_NEED0=/ARCADE/mrdo.zip PC_END=9000 \
        PC_SCRIPT="4000:key=* 4150:key= 5000:key=1 5150:key= 8000:snap=lives" \
        run mr-do-dips-menu "$kit/src" 'note "MD [0-9]+/s'
    want_lives mr-do-dips-menu lives 2
    want_dip "$out/card-dips-menu.cdr" "the menu's, as it was" "$zeros"
    PC_CARD=$out/card-dips-old.cdr PC_NEED0=/ARCADE/mrdo.zip PC_END=12000 \
        PC_SCRIPT="$page 5000:joy=fire 5100:joy= 5500:snap=back $game" \
        run mr-do-dips-old "$kit/src" 'note "Mr\. Do!: settings not saved"'
    want_lives mr-do-dips-old lives 4
    want_dip "$out/card-dips-old.cdr" "not made" none
    # the page as it opened: the menu's 16 zeros read as MAME's defaults,
    # the same page as with no file
    if python3 -I "$kit/tools/png256.py" same "$out/mr-do-dips/page.png" "$out/mr-do-dips-old/page.png" >/dev/null 2>&1
    then echo "  mr-do-dips: the menu's file opens the page at MAME's defaults, as no file does"
    else echo "  FAIL: mr-do-dips/page.png isn't mr-do-dips-old/page.png"; status=1; fi
  fi
fi
# ---- the examples ----
# (left out with examples/: tools/new-plugin.py --examples keeps them)

[ $status = 0 ] && echo "all checks passed (pictures: $out/*/screen.png)"
exit $status
