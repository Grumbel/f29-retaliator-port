#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
# SPDX-License-Identifier: GPL-3.0-or-later
#
# The same for the DOS version as tests/smoke.sh for the Amiga's: through the
# menus, a flight, a savestate that must go on like the run it was made in, sound,
# old sound effects that leave the game as it is with the new ones, the pilots'
# log, and in all four theatres native 3D scenes that look like the original's and
# do not change the game.
# Usage: tests/smoke_dos.sh DIRECTORY [OUTDIR]     (F29 names the program to test)
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
game=$(realpath "$1")
out=$(realpath -m "${2:-$(mktemp -d)}")
f29=$(realpath "${F29:-$here/../build/f29rx}")
fail() { echo "FAIL: $*" >&2; exit 1; }
colors() { tail -c +16 "$1" | xxd -p -c 3 | awk '!seen[$0]++ { ++n } END { print n }'; }
play() {  # directory, options; the script comes from stdin
  mkdir -p "$out/$1" && cd "$out/$1" && rm -f ./*.ppm ./*.ram ./*.wav && cat > script.txt
  timeout 60 "$f29" --dos --headless --wav sound.wav "${@:2}" --script script.txt "$game" > log.txt 2>&1 || fail "$1: $(tail -1 log.txt)"
}
silent() { [ "$(tail -c +45 "$1" | tr -d '\0' | wc -c)" -eq 0 ]; }
# Any answer will do for the question about the manual.
( { echo "900 key Space"; echo "+200 key Return"; echo "+300 key Return"; echo "+300 key 1"; echo "+30 key Return"
    echo "+300 key Return"; echo "+200 key Space"; echo "+300 shot menu.ppm"; echo "+1 save menu.state"
    echo "+1 key 6"; echo "+300 key Space"; echo "+120 shot start.ppm"; echo "+1 save on.state"
    echo "+1 joy dr"; echo "+60 joy -"; echo "+20 shot turn.ppm"; echo "+0 ram turn.ram"; echo "+1 quit"; } | play flight --no-save )
[ "$(colors "$out/flight/start.ppm")" -ge 12 ] || fail "the flight has not started"
! cmp -s "$out"/flight/{start,turn}.ppm || fail "the joystick does not steer"
! silent "$out/flight/sound.wav" || fail "there is no sound"
pids=()
( { echo "0 load ../flight/on.state"; echo "0 set effects 0"; echo "1 joy dr"; echo "61 joy -"
    echo "81 shot turn.ppm"; echo "81 ram turn.ram"; echo "82 quit"; } | play again --no-save
  cmp "$out"/{flight,again}/turn.ram
  cmp "$out"/{flight,again}/turn.ppm ) & pids+=($!)
rm -rf "$out/log/saved"
( { echo "0 load ../flight/menu.state"; echo "5 key Escape"; echo "105 key Y"; echo "1000 quit"; } | play log --state-dir "$out/log/saved"
  [ -s "$(ls "$out"/log/saved/dos-*.log 2>/dev/null)" ] || fail "the pilots' log was not saved" ) & pids+=($!)
theatre() (
  { echo "0 load ../flight/menu.state"; echo "1 key 2"; echo "+200 key $1"; echo "+300 key 6"; echo "+500 key Space"
    echo "+200 set native $2"; echo "+0 set smooth 0"; echo "+0 set specks 0"; echo "+0 set haze 0"; echo "+0 set distance 1"; echo "+1 joy dr"; echo "+20 joy -"
    for view in F1 F5 F6; do
      echo "+1 key $view"; echo "+60 shot $view.ppm"; [ "$2" = 0 ] || echo "+0 view $view-native.ppm"
    done
    # No picture may fall back to the original, not even while the acceleration of a
    # tight turn changes the palette.
    echo "+1 key F1"; echo "+20 joy dl"
    for _ in {1..150}; do echo "+1 shot step.ppm"; [ "$2" = 0 ] || echo "+0 view step.ppm"; done
    echo "+0 ram end.ram"; echo "+1 quit"; } | play "theatre$1-$2" --no-save
  ! grep -q "no native scene" "$out/theatre$1-$2/log.txt" || fail "theatre $1: a picture of the flight has no native scene"
)
for i in 1 2 3 4; do
  ( theatre $i 0 & theatre $i 1; wait $!
    cmp "$out/theatre$i"-{0,1}/end.ram
    python3 -I "$here/same_scene.py" "$out/theatre$i-1"/F{1,5,6}.ppm ) & pids+=($!)
done
for pid in "${pids[@]}"; do wait "$pid"; done
echo "PASS: screenshots in $out"
