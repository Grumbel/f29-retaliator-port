<!-- SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com> -->
<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# f29rx for the R36S (ArkOS) and other PortMaster handhelds

Port of the 1990 Amiga game *F-29 Retaliator*. The original code runs on an emulated Amiga; the
picture and 3D scenes are drawn with OpenGL ES 3.0. Native aarch64, linked
against an ArkOS-era (Ubuntu 19.10) userland. SDL3 comes in `libs/` because
ArkOS does not ship it.

The game disk is not included. Put an ADF image, or a ZIP file with one
inside, into the `f29rx/` folder next to the program.

## Install

Copy `F29RX.sh` and the `f29rx/` folder to `/roms/ports/`, or
put the zip into `ports/PortMaster/autoinstall/` and start PortMaster once.
Then copy the disk into `/roms/ports/f29rx/`.

## Controls

| Button | Action |
|---|---|
| Left stick | fly |
| Right stick up / down | throttle |
| A / RT | fire |
| B | next weapon |
| X | lock a target |
| Y | drop the lock |
| D-pad up / left / down / right | brakes, flaps, gear, level the plane |
| LB, RB + LB | flare, chaff (also R3, L3) |
| RB + D-pad left / up / right / down | displays 1, 2, 3, stealth |
| RB + A / B / X / Y | afterburner, radar range, cycle cockpit views, HUD |
| Select, RB + Select | pause, Escape (twice: eject) |
| Start | the port's menu (savestates, graphics, controls) |
| Select+Start | quit |

Saves and the copied disk stay in `f29rx/conf/`.

Source and licence (GPL-3.0-or-later): https://github.com/f29rx/f29rx
