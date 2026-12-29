<!-- SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com> -->
<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Head-mounted display (`--vr`)

`--vr` renders F-29 Retaliator's native 3D scenes and a full 3D cockpit to an
OpenXR head-mounted display. Look around the aircraft to see the real F-29
forward-swept wings or F-22 ATF stealth airframe, read the three live MFDs and
domed RWR scope, or look down to watch the stick and twin throttles move.

```sh
f29-retaliator --vr DISK
f29-retaliator --vr --vr-cockpit hybrid DISK
f29-retaliator --vr --vr-mono DISK
```

Press **Ctrl+R** (or **F12 → Recentre VR view**) to set your current head
position and heading as straight ahead. The **F12** menu lets you switch
between the **3D** and **hybrid** cockpit, adjust the hybrid panel distance
(0.5–1.5 m or infinity), and override eye separation.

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
    power/fuel bars, STALL/THREAT/ARM/RUN lamps, and the convex circular RWR
    scope live from the game's framebuffer.
  * Tub, beveled sills with hazard stripes and grab handles, ejection seat,
    side consoles, canopy bow, rounded-top HUD combiner, and animated center
    stick (`$13410`/`$1340e`) and twin throttles (`$13112`/`$11ae8`).
  * Live exterior airframe shell (`build_airframe`) extracted directly from the
    running game's `SWAPFSW.3D` / `SWAPATF.3D` model in RAM (`$12ac2+$2c`),
    rendered in its own depth pass so the closed fuselage never clips through
    the interior.

## Testing without a headset

* `ctest --test-dir build`: `vr_view` checks OpenXR/seat/F-29 camera math;
  `vr_cockpit` checks panel coverage, RWR dome convexity, perpendicular/square
  instrument plates, and stick/throttle travel and interpolation.
* `tests/check_vr.sh DISK [STATE]`: uses `F29_VR_SIM="yaw,pitch,roll[,fov[,size[,ipd_mm]]]"`
  with `SDL_VIDEO_DRIVER=offscreen` to verify mono/stereo rendering, collimated
  HUD zero-disparity, 3D/hybrid panel stereo disparity, stick deflection, and
  RAM equivalence with headless emulation.
