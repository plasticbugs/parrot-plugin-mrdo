#!/bin/sh
# trace.sh [seconds] -- the Z80 against MAME's, instruction by instruction.
#
# MAME's debugger (headless, mame.sh, -debug -debugger none) traces the
# Z80 from the second frame in the attract mode: each instruction's
# registers and the CPU's total cycles. md_host writes the same from the
# model (-trace). Every line must be the same. Everything goes under
# $TMPDIR (MD_WORK).
set -e
here=$(cd "$(dirname "$0")" && pwd)
src=$(cd "$here/../../src" && pwd)
secs=${1:-2}
work=${MD_WORK:-${TMPDIR:-/tmp}/mrdo-test}
set_dir=$("$here/setup.sh")
out="$work/trace"
rm -rf "${out:?}"; mkdir -p "$out/cfg"
cc -O2 -Wall -I"$src" -o "$out/md_host" "$here/md_host.c" "$src/md.c" "$src/z80.c"
"$out/md_host" "$set_dir/mrdo" -frames $(( secs * 60 + 10 )) -trace "$out/model.tr" 2>/dev/null
cat > "$out/trace.lua" <<LUA
if not _G.md_traced then
  _G.md_traced = true
  _G.md_n = 0
  _G.md_sub = emu.register_frame_done(function()
    _G.md_n = _G.md_n + 1
    if _G.md_n ~= 2 then return end
    manager.machine.debugger.visible_cpu = manager.machine.devices[':maincpu']
    manager.machine.debugger:command('trace $out/mame.tr,maincpu,noloop,{tracelog "@ %04X %04X %04X %04X %04X %04X %04X %04X %d\\\\n",pc,sp,af,bc,de,hl,ix,iy,totalcycles}')
  end)
end
LUA
MAME_ROMPATH="$set_dir" MAME_SECONDS=$secs "$here/mame.sh" mrdo -debug -debugger none -cfg_directory "$out/cfg" \
    -autoboot_delay 0 -autoboot_script "$out/trace.lua" >"$out/mame.log" 2>&1 || true
python3 -I - "$out" <<'PY'
import sys
out = sys.argv[1]
def at_lines(path):
    with open(path) as f:
        return [l.split() for l in f if l.startswith("@ ")]
mame = at_lines(f"{out}/mame.tr")[:-1]          # (the last may be cut off by the exit)
model = at_lines(f"{out}/model.tr")
if not mame:
    print("MAME wrote no trace (see mame.log)"); sys.exit(1)
start = next((i for i, l in enumerate(model) if l == mame[0]), None)
if start is None:
    print(f"MAME's first line isn't in the model's: {' '.join(mame[0])}"); sys.exit(1)
n = min(len(mame), len(model) - start)
for i in range(n):
    if mame[i] != model[start + i]:
        print(f"instruction {i} differs\n  MAME  {' '.join(mame[i])}\n  model {' '.join(model[start + i])}")
        for k in range(max(0, i - 4), i):
            print(f"  before {' '.join(mame[k])}")
        sys.exit(1)
print(f"Z80: {n} instructions the same, registers and cycle counts (from cycle {mame[0][-1]})")
PY
