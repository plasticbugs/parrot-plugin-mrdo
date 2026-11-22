#!/bin/sh
# mamerun.sh SETDIR OUTDIR SCRIPT FRAMES [PIXEVERY] -- MAME's mrdo, headless
# (mame.sh), with mddump.lua: OUTDIR/mame.dump, mame.psg, mame.prot (and
# mame.pix). MD_WAV set: MAME's sound to that file too (-wavwrite, 48 kHz).
set -e
here=$(cd "$(dirname "$0")" && pwd)
set_dir=$1; out=$2; script=$3; frames=$4; pixevery=${5:-0}
mkdir -p "$out" "$out/cfg"
pix=
[ "$pixevery" -gt 0 ] && pix="$out/mame.pix"
secs=$(( frames / 60 + 30 ))
MD_SCRIPT="$script" MD_DUMP="$out/mame.dump" MD_FRAMES="$frames" MD_PIX="$pix" MD_PIXEVERY="$pixevery" \
MD_PSG="$out/mame.psg" MD_PROT="$out/mame.prot" \
MAME_ROMPATH="$set_dir" MAME_SECONDS=$secs "$here/mame.sh" mrdo -cfg_directory "$out/cfg" \
    -autoboot_delay 0 -autoboot_script "$here/mddump.lua" ${MD_WAV:+-wavwrite "$MD_WAV"} >"$out/mame.log" 2>&1 || true
