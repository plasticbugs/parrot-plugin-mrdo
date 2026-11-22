#!/bin/sh
# armcount.sh [lists] [--from n] [--profile [--blocks FN]] [--top n] [--trace FILE]
# -- what a list costs the cart: the board, the picture, the sound and the
# list, built for the Cortex-M33 with the plugin's flags (CMakeLists.txt:
# Release's -O3, the board's files -fno-data-sections), run on Unicorn with
# its instructions and cycles counted (armcount.py, Donkey Kong's), through
# the scripted game (mdscript.py game). ARM_PY: a Python with unicorn,
# capstone and pyelftools.
set -e
here=$(cd "$(dirname "$0")" && pwd)
src=$(cd "$here/../../src" && pwd)
sdk=$(cd "$here/../../sdk/firmware/revc/sdk" && pwd)
work=${MD_WORK:-${TMPDIR:-/tmp}/mrdo-test}
set_dir=$("$here/setup.sh")
out="$work/arm"
mkdir -p "$out"
python3 -I "$here/mdscript.py" game > "$out/script.txt"
cflags="-mcpu=cortex-m33 -mthumb -march=armv8-m.main+fp+dsp -mfloat-abi=softfp -mfpu=fpv5-sp-d16 -g -DNDEBUG -O3
    -DMD_NO_TRACE ${MD_CFLAGS:-} -ffunction-sections -fdata-sections -I$src -I$sdk"
objs=
for f in "$here/arm_bench.c" "$src/md.c" "$src/z80.c" "$src/mdcv.c" "$src/mdrun.c" "$src/mdsnd.c" "$sdk/cvscale.c"; do
    case $(basename "$f") in md.c|z80.c) extra=-fno-data-sections ;; *) extra= ;; esac
    o="$out/$(basename "$f" .c).o"
    # shellcheck disable=SC2086
    arm-none-eabi-gcc $cflags $extra -c -o "$o" "$f"
    objs="$objs $o"
done
# shellcheck disable=SC2086
arm-none-eabi-gcc $cflags -Wl,--gc-sections -nostartfiles \
    -Wl,-e,bench_init -Wl,-Ttext=0x20000000 -Wl,--undefined=bench_list -Wl,--undefined=bench_maincpu \
    -o "$out/bench.elf" $objs -lm 2>&1 |
    grep -v "warning: cannot find entry\|_exit\|not implemented\|_sbrk\|_write\|_close\|_lseek\|_read\|_fstat\|_isatty\|_getpid\|_kill" || true
exec "${ARM_PY:-python3}" -I "$here/armcount.py" "$out/bench.elf" "$set_dir/mrdo" "$out/script.txt" "$@"
