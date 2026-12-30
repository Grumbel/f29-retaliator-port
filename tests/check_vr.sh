#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Integration test of --vr without a headset (uses F29_VR_SIM and offscreen GL), and of
# the 3D cockpit on a monitor.
# Usage: tests/check_vr.sh DISK [STATE]
set -euo pipefail

if [ "$#" -lt 1 ]; then
  echo "usage: $0 DISK [FLIGHT_STATE]" >&2
  exit 2
fi
here=$(cd "$(dirname "$0")" && pwd)
disk=$(realpath "$1")
f29=$(realpath "${F29:-$here/../build/f29rx}")
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
export SDL_VIDEO_DRIVER=offscreen SDL_AUDIODRIVER=dummy XDG_CONFIG_HOME="$tmp/config"

state=${2:-}
if [ -z "$state" ]; then
  state="$tmp/flight.state"
  cat > "$tmp/boot.txt" <<EOF
1500 key T
+20 key Return
+100 key 1
+300 key 6
+700 save $state
+1 quit
EOF
  timeout 120 "$f29" --headless --no-save --script "$tmp/boot.txt" "$disk" > "$tmp/boot.log" 2>&1
fi

# Baseline headless RAM dump for determinism check.
cat > "$tmp/ref.txt" <<EOF
0 load $state
1 joy dr
45 ram $tmp/ref.ram
46 quit
EOF
pids=()  # the runs do not depend on each other
timeout 120 "$f29" --headless --no-save --script "$tmp/ref.txt" "$disk" > "$tmp/ref.log" 2>&1 & pids+=($!)

run_vr() {
  local name=$1 sim=$2
  shift 2
  cat > "$tmp/$name.txt" <<EOF
0 load $state
20 view $tmp/$name.ppm
21 quit
EOF
  timeout 120 env F29_VR_SIM="$sim" "$f29" --vr --fast --no-save "$@" --script "$tmp/$name.txt" "$disk" > "$tmp/$name.log" 2>&1
}

run_vr ahead_mono "0,0,0,90,640,0" & pids+=($!)
run_vr ahead_3d   "0,0,0,90,640,64" & pids+=($!)
run_vr hybrid     "0,0,0,90,640,64" --vr-cockpit hybrid & pids+=($!)
run_vr right_3d   "85,-10,0,90,640,64" & pids+=($!)
run_vr up_3d      "0,55,0,90,640,64" & pids+=($!)
run_vr down_idle  "0,-40,0,90,640,0" & pids+=($!)

cat > "$tmp/stick.txt" <<EOF
0 load $state
1 joy dr
45 view $tmp/down_stick.ppm
45 ram $tmp/vr.ram
46 quit
EOF
timeout 120 env F29_VR_SIM="0,-40,0,90,640,0" "$f29" --vr --fast --no-save --script "$tmp/stick.txt" "$disk" > "$tmp/stick.log" 2>&1 & pids+=($!)

cat > "$tmp/lamps.txt" <<EOF
0 load $state
1 key G
+20 key B
+60 view $tmp/lamps.ppm
+1 quit
EOF
timeout 120 env F29_VR_SIM="0,0,0,90,640,0" "$f29" --vr --fast --no-save --script "$tmp/lamps.txt" "$disk" > "$tmp/lamps.log" 2>&1 & pids+=($!)

cat > "$tmp/menu.txt" <<EOF
0 load $state
20 menu toggle
20 view $tmp/menu.ppm
20 quit
EOF
timeout 120 env F29_VR_SIM="0,-20,0,110,640,64" "$f29" --vr --fast --no-save --script "$tmp/menu.txt" "$disk" > "$tmp/menu.log" 2>&1 & pids+=($!)

cat > "$tmp/monitor.txt" <<EOF
0 load $state
0 set native 1
0 set cockpit 1
1 joy dr
20 view $tmp/monitor.ppm
20 look 0 -40
20 view $tmp/monitor_down.ppm
45 ram $tmp/monitor.ram
46 quit
EOF
timeout 120 "$f29" --fast --no-save --geometry 1024x600 --script "$tmp/monitor.txt" "$disk" > "$tmp/monitor.log" 2>&1 & pids+=($!)

# The head is pressed down in a turn, on a monitor and, if wanted, in VR.
for motion in 0 2; do
  cat > "$tmp/pull$motion.txt" <<EOF
0 load $state
0 set native 1
0 set cockpit 1
0 set motion $motion
0 set vr_motion $motion
1 joy d
44 view $tmp/pull$motion.ppm
45 ram $tmp/pull$motion.ram
46 quit
EOF
  sed "s/pull$motion/vr_pull$motion/" "$tmp/pull$motion.txt" > "$tmp/vr_pull$motion.txt"
  timeout 120 "$f29" --fast --no-save --geometry 1024x600 --script "$tmp/pull$motion.txt" "$disk" > "$tmp/pull$motion.log" 2>&1 & pids+=($!)
  timeout 120 env F29_VR_SIM="0,0,0,90,640,64" "$f29" --vr --fast --no-save --script "$tmp/vr_pull$motion.txt" "$disk" > "$tmp/vr_pull$motion.log" 2>&1 & pids+=($!)
done

cat > "$tmp/wide.txt" <<EOF
0 load $state
0 set native 1
0 set cockpit 1
20 view $tmp/wide.ppm
20 set fov 120
20 view $tmp/wide_120.ppm
21 quit
EOF
timeout 120 "$f29" --fast --no-save --geometry 1400x600 --script "$tmp/wide.txt" "$disk" > "$tmp/wide.log" 2>&1 & pids+=($!)
for pid in "${pids[@]}"; do wait "$pid" || { tail -n 3 "$tmp"/*.log >&2; exit 1; }; done

# VR rendering must not affect guest RAM at all.
cmp "$tmp/ref.ram" "$tmp/vr.ram"
cmp "$tmp/ref.ram" "$tmp/monitor.ram"
for run in pull2 vr_pull0 vr_pull2; do cmp "$tmp/pull0.ram" "$tmp/$run.ram"; done

python3 - "$tmp/ahead_mono.ppm" "$tmp/ahead_3d.ppm" "$tmp/hybrid.ppm" "$tmp/right_3d.ppm" "$tmp/up_3d.ppm" "$tmp/down_idle.ppm" "$tmp/down_stick.ppm" "$tmp/lamps.ppm" "$tmp/menu.ppm" "$tmp/monitor.ppm" "$tmp/monitor_down.ppm" "$tmp/wide.ppm" "$tmp/wide_120.ppm" "$tmp"/{pull0,pull2,vr_pull0,vr_pull2}.ppm <<'EOF'
import sys

def ppm(path):
    raw = open(path, "rb").read()
    hdr, body = raw.split(b"\n255\n", 1)
    w, h = map(int, [l for l in hdr.splitlines() if not l.startswith(b"#")][1].split())
    return w, h, lambda x, y: (body[(y*w + x)*3], body[(y*w + x)*3 + 1], body[(y*w + x)*3 + 2])

w, h, mono = ppm(sys.argv[1])
_, _, stereo = ppm(sys.argv[2])
_, _, hybrid = ppm(sys.argv[3])
_, _, right = ppm(sys.argv[4])
_, _, up = ppm(sys.argv[5])
_, _, idle = ppm(sys.argv[6])
_, _, stick = ppm(sys.argv[7])
_, _, lamps = ppm(sys.argv[8])

E = 640
assert (w, h) == (2 * E, E), f"unexpected size {w}x{h}"

# 1. Mono: left and right eyes must be identical.
mono_diff = sum(mono(x, y) != mono(E + x, y) for y in range(0, E, 4) for x in range(0, E, 4))
assert mono_diff == 0, f"mono eyes differ in {mono_diff} pixels"

# 2. Collimated HUD symbols (white pixels in central HUD area) must sit at infinity:
#    identical in left and right eyes even in 64 mm stereo!
def is_white(c): return c[0] > 220 and c[1] > 220 and c[2] > 220
hud_pts = [(x, y) for y in range(255, 345) for x in range(220, 420) if is_white(stereo(x, y))]
assert len(hud_pts) > 100, f"expected HUD symbols, found {len(hud_pts)} white pixels"
hud_stereo_diff = sum(not is_white(stereo(E + x, y)) for x, y in hud_pts)
assert hud_stereo_diff == 0, f"HUD symbols shifted between stereo eyes ({hud_stereo_diff}/{len(hud_pts)})"

# 3. 3D cockpit MFDs must have positive left-eye stereo disparity (left eye sees them further right).
def is_green(c): return c[1] > 80 and c[1] > c[0] * 1.4 and c[1] > c[2] * 1.4
def disparity(view, box):
    x0, y0, x1, y1 = box
    marks = [(x, y) for y in range(y0, y1) for x in range(x0, x1) if is_green(view(x, y))]
    assert len(marks) > 100, f"too few green instrument pixels in {box}: {len(marks)}"
    best = max(range(10, 50), key=lambda d: sum(is_green(view(E + x - d, y)) for x, y in marks if 0 <= x - d < E))
    return best

rwr_disp = disparity(stereo, (420, 405, 495, 470))
left_mfd_disp = disparity(stereo, (95, 455, 240, 575))
assert 20 <= rwr_disp <= 45 and 20 <= left_mfd_disp <= 45, f"unexpected disparities: rwr={rwr_disp}, left_mfd={left_mfd_disp}"

# 4. Hybrid mode renders distinct flat panel at 0.7 m and keeps HUD collimated.
hyb_hud_diff = sum(not is_white(hybrid(E + x, y)) for x, y in hud_pts)
assert hyb_hud_diff == 0, f"hybrid HUD shifted between stereo eyes ({hyb_hud_diff})"
hyb_disp = disparity(hybrid, (120, 440, 260, 535))
assert 20 <= hyb_disp <= 45, f"unexpected hybrid panel disparity {hyb_disp}"

# 5. Head looking up sees open sky overhead; looking right sees sill/horizon.
sky = up(E // 2, 40)
assert sky[2] > sky[0] + 40, f"expected blue sky overhead, got {sky}"
assert right(E // 2, 40)[2] > right(E // 2, 40)[0] + 40, "expected sky looking right"

# 6. Animated stick (red weapon button) moves right when joystick pulls down-right.
def is_red(c): return c[0] > 140 and c[0] > c[1] * 2 and c[0] > c[2] * 2
def red_cx(view):
    xs = [x for y in range(340, 560) for x in range(250, 390) if is_red(view(x, y))]
    assert len(xs) > 15, f"stick red button not found ({len(xs)} px)"
    return sum(xs) / len(xs)

cx_idle = red_cx(idle)
cx_stick = red_cx(stick)
assert cx_stick > cx_idle + 10, f"stick did not deflect right: idle={cx_idle:.1f}, deflected={cx_stick:.1f}"

# 7. GEAR and BRKS light up on the left of the panel, beside the left MFD.
def lit(view): return sum(max(view(x, y)) > 90 for y in range(475, 575) for x in range(5, 72))
assert lit(lamps) > lit(mono) + 150, f"no gear and brake lamps: {lit(mono)} -> {lit(lamps)} px"

# 8. The menu is ahead, its columns are beside it, and the displays below stay in view.
_, _, menu = ppm(sys.argv[9])
def bar(c): return 160 < c[0] < 200 and c[1] < 45 and c[2] < 35  # a title bar
for name, x0, x1 in (("flight", 0, 200), ("menu", 220, 420), ("systems", 440, 640)):
    n = sum(bar(menu(x, y)) for y in range(60, 300, 2) for x in range(x0, x1, 2))
    assert n > 150, f"no {name} panel ({n} px)"
assert sum(is_green(menu(x, y)) for y in range(300, 380) for x in range(380, 480)) > 100, "the menu hides the radar"

# 9. On a monitor: HUD and displays ahead, the stick when looking down.
w, h, monitor = ppm(sys.argv[10])
_, _, down = ppm(sys.argv[11])
assert (w, h) == (1024, 600), f"unexpected monitor size {w}x{h}"
assert sum(is_white(monitor(x, y)) for y in range(60, 270) for x in range(380, 645)) > 300, "no HUD on the monitor"
assert sum(is_green(monitor(x, y)) for y in range(400, 580) for x in range(670, 900)) > 500, "no radar on the monitor"
def reds(view): return sum(is_red(view(x, y)) for y in range(100, 600, 2) for x in range(400, 620, 2))
assert reds(down) > 20, "no stick when looking down on the monitor"

# 10. A wide window is filled to both sides; a larger field of view makes the displays smaller.
w, h, wide = ppm(sys.argv[12])
_, _, wide_120 = ppm(sys.argv[13])
assert (w, h) == (1400, 600), f"unexpected wide size {w}x{h}"
for x0 in (0, w - 40):
    n = sum(max(wide(x, y)) > 20 for y in range(0, h, 4) for x in range(x0, x0 + 40, 4))
    assert n > 750, f"the wide window has a black border at {x0} ({n} px)"
def greens(view): return sum(is_green(view(x, y)) for y in range(0, h, 2) for x in range(0, w, 2))
assert 0 < greens(wide_120) < greens(wide) * .6, "the field of view does not change the picture"

# 11. A load presses the head down: the displays go up in the picture. In VR the HUD stays.
def top_of_displays(path):
    w, h, view = ppm(path)
    rows = [sum(is_green(view(x, y)) for x in range(0, min(w, 1024), 2)) for y in range(h // 3, h)]
    return next(y for y, n in enumerate(rows) if n > 5)
still, pulled, vr_still, vr_pulled = sys.argv[14:18]
assert top_of_displays(pulled) < top_of_displays(still) - 15, "a load does not press the head down"
assert top_of_displays(vr_pulled) < top_of_displays(vr_still) - 3, "a load does not move the cockpit in VR"
_, _, a = ppm(vr_still)
_, _, b = ppm(vr_pulled)
hud = [(x, y) for y in range(255, 320) for x in range(220, 420) if is_white(a(x, y))]
assert len(hud) > 50 and all(is_white(b(x, y)) for x, y in hud), "the load turns the view in VR"

print(f"VR checks OK: HUD {len(hud_pts)} px at infinity (0 disparity), RWR disp {rwr_disp}px, "
      f"left MFD disp {left_mfd_disp}px, hybrid disp {hyb_disp}px, stick button x={cx_idle:.1f}->{cx_stick:.1f}")
EOF
echo "PASS: check_vr.sh"
