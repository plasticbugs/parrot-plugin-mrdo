#!/bin/sh
# Run MAME headless: test/mrdo/mame.sh <system> [MAME options...]
#
# Copied from the Donkey Kong plugin's tools/mame.sh: general (any
# system, the ROM path from MAME_ROMPATH, MAME's cfg and nvram folders under
# $TMPDIR), with a -seconds_to_run backstop added.
#
# Nothing here may touch the display. `-video none` stops MAME rendering to a
# window but does NOT stop it creating one, and MAME's own defaults are
# fullscreen (window 0, maximize 1), which on macOS makes the desktop jump to
# another Space every time a probe runs. Three measures, because they fail
# independently: SDL_VIDEODRIVER=dummy keeps SDL from opening the display at
# all (it is read before MAME parses anything), -videodriver dummy says the
# same through MAME, and -window -nomaximize means that if a window is
# created regardless it is a small one that steals no Space. Pictures come
# from Lua snapshots, sound from -wavwrite (which -sound none doesn't stop).
#
# Every run gets -seconds_to_run (MAME_SECONDS, default 120) unless the
# caller gives one, so a headless run can't hang.
set -e
case " $* " in
  *" -fullscreen "*|*" -full_screen "*|*" -nowindow "*|*" -maximize "*)
    echo "mame.sh: refusing a fullscreen or maximized option" >&2; exit 2 ;;
esac
sys=$1; shift
scratch=${TMPDIR:-/tmp}/mame-wrapper
mkdir -p "$scratch/cfg" "$scratch/nvram" "$scratch/snap" "$scratch/diff"
str=
case " $* " in
  *" -seconds_to_run "*|*" -str "*) ;;
  *) str="-seconds_to_run ${MAME_SECONDS:-120}" ;;
esac
SDL_VIDEODRIVER=dummy \
exec mame "$sys" ${MAME_ROMPATH:+-rompath "$MAME_ROMPATH"} \
    -video none -videodriver dummy -window -nomaximize \
    -sound none -nothrottle -skip_gameinfo \
    -cfg_directory "$scratch/cfg" -nvram_directory "$scratch/nvram" \
    -snapshot_directory "$scratch/snap" -diff_directory "$scratch/diff" \
    $str "$@"
