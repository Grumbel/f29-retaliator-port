<!-- SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com> -->
<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Head-mounted display (`--vr`)

`--vr` renders the native 3D scenes and a full 3D cockpit to an
OpenXR head-mounted display. Look around the aircraft to see the real F-29
forward-swept wings or F-22 ATF stealth airframe, read the three live MFDs and
domed RWR scope, or look down to watch the stick and twin throttles move.

```sh
f29rx --vr DISK
f29rx --vr --vr-cockpit hybrid DISK
f29rx --vr --vr-mono DISK
```

Press **Ctrl+R** (or **F12 → Recentre VR view**) to set your current head
position and heading as straight ahead. The **F12** menu lets you switch
between the **3D** and **hybrid** cockpit, adjust the hybrid panel distance
(0.5–1.5 m or infinity), and override eye separation. The menu floats in front of
the HUD, with the flight and systems controls on panels to its left and right and
the short brief below like a kneeboard, all turned to the pilot; the displays stay
in view.

Both cockpits work with the DOS version too, whose panel looks a little different.

The 3D cockpit also works without a headset: **F12 → 3D scenes: high resolution →
Cockpit: 3D**. Hold the right mouse button (or the left trigger, with the right
stick) to look around.

## Requirements

* Built with the OpenXR loader (`OpenXR (--vr): ON`, included in `flake.nix` and
  the Windows build).
* A running OpenXR runtime with OpenGL support (SteamVR, Monado, or WiVRn). On
  Linux it uses GLX (X11) or `XR_MNDX_egl_enable` (EGL); on Windows it uses WGL.
* On NixOS with SteamVR, `src/vr.cpp` preloads `libuuid.so.1`, `libGL.so.1`,
  `libEGL.so.1`, and `libvulkan.so.1` from the package's `RUNPATH` / dev-shell
  `LD_LIBRARY_PATH` so `steam-run` is not needed.

## Architecture

* **Stereo world rendering:** `src/did/frame.*` and `src/did/painter.*` project
  the interpolated world-space scene (`did::for_eye`) into each eye's asymmetric
  OpenXR frustum (`did::Projection::from_frustum`) with widened frustum culling
  and `did::UNITS_PER_METRE` (4 ft per world unit).
* **Collimated HUD:** `NativeView` watches planes 0–3 while `$162be` draws HUD
  symbology (`$162be`..`$8418`), separating pure HUD ink from the cockpit and
  painted glass bezel. HUD symbols are drawn at infinity aligned with the 3D
  horizon (`FOCAL = 256`), while the physical combiner frame sits on the glare
  shield so stereo parallax separates them naturally.
* **3D cockpit & airframe (`src/vr_cockpit.hpp`):**
  * Three-plate hinged instrument panel (`F29Panel`) with hinges at `x = 110`
    and `x = 210` matching both `COCKPIT.RAW` (F-29 FSW) and `COCKPIT2.RAW`
    (F-22 ATF), sampling all 3 MFDs, warning annunciators, message strip,
    power/fuel bars, STALL/THREAT/ARM/RUN lamps, the GEAR/FLAP/BRKS lamps
    (`x = 0..21`, `y = 153..197`; blank until one is lit), and the convex
    circular RWR scope live from the game's framebuffer.
  * Tub, beveled sills with hazard stripes and grab handles, ejection seat with
    harness, side consoles, canopy frames, rounded-top HUD combiner, and
    animated center stick (`$13410`/`$1340e`), twin throttles
    (`$13112`/`$11ae8`), and gear, flap and brake levers (bit 0 of
    `$12ac2+$38`, `$13126`, `$13122`).
* **Airframe (`src/vr_airframe.hpp`):** `build_airframe` reads the running
  game's `SWAPFSW.3D` / `SWAPATF.3D` model from RAM (`$12ac2+$2c`).
  * A model's program tests from which side it is seen and draws only those
    faces. `did::every_polygon` follows all branches instead; following only one
    leaves holes in the fuselage.
  * The canopy glass is left out. Its outline is joined to the outer edge of the
    cockpit (`F29Panel::outer_edge`) by one closed strip, so nothing can be seen
    between them, also when leaning out. Everything shares one depth buffer.
  * Wings and fins are two polygons in the same place with different colours.
    They are clockwise from outside; those that face away are drawn second,
    behind the others.
  * The hybrid cockpit does not fill the opening: a lid closes the rest, and it is
    drawn over the airframe.

* **On a monitor:** `GlView::cockpit` draws the same scene, cockpit and HUD as one
  eye of `vr::monitor_view`, whose picture reaches further down than up, as in the
  game, so that the displays are in view. It fills the window. The field of view
  (`fov` in the settings) is that across 16:9 and sets the height of the picture; the
  width follows from the window, but is never less than that of 4:3. With the menu open
  the cockpit is only in the game's part of the picture.
* **G-forces and shaking (`src/motion.hpp`):** `Motion` moves the head on springs,
  from what `NativeView::flight` and `take_jolts` read from the game: load, speed,
  afterburner, stall, and events like explosions. Its time is that of the emulated
  machine. On a monitor (`motion` in the settings) it moves and turns the eye of
  `monitor_view`; in VR (`vr_motion`, off by default) `vr::shift` only moves the
  cockpit around the player, at half the strength.
* **Menu:** `vr::facing_quad` places its panels (`Frontend::draw_vr_menu`).

## Testing without a headset

* `ctest --test-dir build`: `motion` checks the movement of the head; `vr_view` checks OpenXR/seat/F-29 camera math;
  `vr_cockpit` checks panel coverage, RWR dome convexity, perpendicular/square
  instrument plates, lever travel and interpolation, and that the airframe has no
  open edges around the cockpit.
* `tests/check_vr.sh DISK [STATE]`: uses
  `F29_VR_SIM="yaw,pitch,roll[,fov[,size[,ipd_mm[,right,up,forward]]]]"`
  (the last three move the head, in metres)
  with `SDL_VIDEO_DRIVER=offscreen` to verify mono/stereo rendering, collimated
  HUD zero-disparity, 3D/hybrid panel stereo disparity, stick deflection, gear and brake lamps, the menu's panels, the 3D cockpit on a monitor, and
  RAM equivalence with headless emulation.
