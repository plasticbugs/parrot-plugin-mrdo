#!/bin/sh
# soundcmp.sh [frames] -- the ways the sound could reach the console, each
# against MAME's arcade game (-wavwrite), over the scripted game
# (mdscript.py game: a coin, start, round 1 cleared, then the attract mode).
#
#   board   sndsim.c's two SN76489s from MAME's own writes: how near this
#           test's chip model gets (square tones can't match MAME's sample
#           for sample, so this is the floor for the rest)
#   tones   the plugin's way (mdsnd.c), the lists' PSG bytes through
#           sndsim.c's SN76489A
#   console the same lists through the SDK's real kernel on MAME's
#           ColecoVision (tools/mame-replay.sh, MAME_WAV): what a console plays
#   dac     the board's sound as samples through three parked tones (Donkey Kong's way)
#   mix     two tones, and the other four as samples through the third
#
# sndcmp.c measures each at 24 kHz and at the samples' 5,992 Hz (the
# log-spectral distance is the number: lower is nearer). Then
# tools/wavlevel.py, the console's loudness. MAME runs headless (mame.sh,
# mame-replay.sh); the replay needs the ColecoVision BIOS (MAME_ROMPATH).
# Everything goes under $TMPDIR (MD_WORK).
set -e
here=$(cd "$(dirname "$0")" && pwd)
kit=$(cd "$here/../.." && pwd)
src=$kit/src
frames=${1:-5400}
work=${MD_WORK:-${TMPDIR:-/tmp}/mrdo-test}
set_dir=$("$here/setup.sh")
out="$work/sound"
rm -rf "${out:?}"; mkdir -p "$out"
python3 -I "$here/mdscript.py" game > "$out/script.txt"
cc -O2 -Wall -o "$out/sndcmp" "$here/sndcmp.c" -lm
cc -O2 -Wall -Wextra -I"$src" -o "$out/sndsim" "$here/sndsim.c" "$src/mdsnd.c" -lm
cc -O2 -Wall -Wextra -I"$src" -I"$kit/sdk/firmware/revc/sdk" -o "$out/cart_host" "$here/cart_host.c" "$src/md.c" "$src/z80.c" \
    "$src/mdcv.c" "$src/mdrun.c" "$src/mdsnd.c" "$kit/sdk/firmware/revc/sdk/cvscale.c" -lm
MD_WAV="$out/arcade.wav" "$here/mamerun.sh" "$set_dir" "$out/mame" "$out/script.txt" "$frames"
# the lists in the board's time: a list is 59,736 of the console's T, a frame 1/59.943 s
lists=$(( frames * 59923 / 59943 ))
"$out/cart_host" "$set_dir/mrdo" -lists "$lists" -fscript "$out/script.txt" -psg "$out/lists.psg" -bin "$out/lists.bin" > "$out/cart.txt"
"$out/sndsim" board "$out/mame/mame.psg" "$out/board.wav"
"$out/sndsim" tones "$out/lists.psg" "$out/tones.wav"
"$out/sndsim" dac "$out/mame/mame.psg" "$out/dac.wav"
"$out/sndsim" mix "$out/mame/mame.psg" "$out/mix.wav"
MAME_WAV="$out/console.wav" "$kit/tools/mame-replay.sh" "$out/lists.bin" "$out/replay" $(( frames / 60 + 60 )) > "$out/replay.log" 2>&1 ||
    { tail -3 "$out/replay.log"; exit 1; }
for w in board tones console dac mix; do
    skip=0
    [ $w = console ] && skip=200       # (the console's BIOS, before the first list)
    echo "$w:"
    "$out/sndcmp" -skip $skip "$out/arcade.wav" "$out/$w.wav" | sed -n 2p | sed 's/^/  24 kHz:  /'
    "$out/sndcmp" -skip $skip -rate 5992 "$out/arcade.wav" "$out/$w.wav" | sed -n 2p | sed 's/^/  5992 Hz: /'
done
echo "loudness (a ColecoVision cartridge: -20.5 to -23.9 dBFS rms):"
python3 -I "$kit/tools/wavlevel.py" "$out/arcade.wav" "$out/console.wav" | sed 's/^/  /'
