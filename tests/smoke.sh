#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Enrols a pilot, then flies in all four theatres at once from a savestate. A
# savestate must go on exactly like the run it was made in, and the pilot's log
# must reach the saved copy of the disk.
# Usage: tests/smoke.sh DISK [OUTDIR]     (F29 names the program to test)
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
disk=$(realpath "$1")
out=$(realpath -m "${2:-$(mktemp -d)}")
f29=$(realpath "${F29:-$here/../build/f29-retaliator}")
fail() { echo "FAIL: $*" >&2; exit 1; }
colors() { tail -c +16 "$1" | xxd -p -c 3 | awk '!seen[$0]++ { ++n } END { print n }'; }
play() {  # directory, options; the script comes from stdin
  mkdir -p "$out/$1" && cd "$out/$1" && rm -f ./*.ppm ./*.ram ./*.adf && cat > script.txt
  timeout 120 "$f29" --headless "${2:---no-save}" ${3:+"$3"} --script script.txt "$disk" > log.txt 2>&1 || fail "$1: $(tail -1 log.txt)"
}
theatre() (
  { echo "0 load ../menu/menu.state"; echo "20 key $1"; echo "+300 key 6"; echo "+700 shot start.ppm"
    echo "+1 save on.state"; echo "+1 joy dr"; echo "+60 joy -"; echo "+20 shot turn.ppm"; echo "+0 ram turn.ram"
    echo "+1 quit"; } | play "theatre$1"
  [ "$(colors "$out/theatre$1/start.ppm")" -ge 12 ] || fail "theatre $1 has not started"
  ! cmp -s "$out/theatre$1"/{start,turn}.ppm || fail "theatre $1: the joystick does not steer"
)
( { echo "1500 key T"; echo "+20 key Return"; echo "+100 shot menu.ppm"; echo "+1 save menu.state"; echo "+1 quit"; } | play menu )
[ "$(colors "$out/menu/menu.ppm")" -ge 6 ] || fail "no menu"
pids=()
for i in 1 2 3 4; do theatre $i & pids+=($!); done
for pid in "${pids[@]}"; do wait "$pid"; done
( { echo "0 load ../theatre1/on.state"; echo "1 joy dr"; echo "61 joy -"
    echo "81 shot turn.ppm"; echo "81 ram turn.ram"; echo "82 quit"; } | play again )
cmp "$out"/{theatre1,again}/turn.ram
cmp "$out"/{theatre1,again}/turn.ppm
# Falls out of the sky at full throttle, then keeps the log.
( { echo "0 load ../theatre1/on.state"; echo "3500 shot crash.ppm"; echo "+1 key Space"; echo "+500 shot ask.ppm"
    echo "+1 key Return"; echo "+600 quit"; } | play log --save-dir "$out/log" )
[ -n "$(ls "$out"/log/*.adf 2>/dev/null)" ] || fail "the pilot's log was not saved"
# The same picture with native 3D scenes, which must not change the game.
( { echo "0 load ../theatre1/on.state"; echo "0 set native 1"; echo "1 joy dr"; echo "61 joy -"
    echo "81 view view.ppm"; echo "81 ram turn.ram"; echo "82 quit"; } | play native )
cmp "$out"/{theatre1,native}/turn.ram
[ -s "$out/native/view.ppm" ] || fail "no native scene"
# The native 3D scenes must be the same as the original's.
render=$(dirname "$f29")/did_render
if [ -x "$render" ]; then
  pids=()
  for i in 1 2 3 4; do
    timeout 120 "$render" --frames 300 "$disk" "$out/theatre$i/on.state" > "$out/theatre$i/scenes.txt" 2>&1 & pids+=($!)
    timeout 120 "$render" --fuzz 5000 --seed $i "$disk" "$out/theatre$i/on.state" > "$out/theatre$i/fuzz.txt" 2>&1 & pids+=($!)
  done
  for pid in "${pids[@]}"; do wait "$pid" || fail "native scenes differ, see $out/theatre*/{scenes,fuzz}.txt"; done
fi
echo "PASS: screenshots in $out"
