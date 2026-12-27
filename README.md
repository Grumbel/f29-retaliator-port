<!-- SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com> -->
<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# F-29 Retaliator

Port of the Amiga game *F-29 Retaliator* (Digital Image Design/Ocean, 1990) to
Linux. The original code runs on an emulated 68000 and custom chips; picture,
sound and input go through SDL3. No Kickstart ROM is needed, but the game's disk
is. It is not part of this repository and must not be committed.

    nix run . -- "F-29 Retaliator (1990)(Ocean)[cr SKR].adf"

or, with SDL3 and zlib installed (`nix develop` provides them):

    cmake -B build && cmake --build build
    build/f29-retaliator DISK

DISK is an ADF image, a ZIP file with it inside, or a directory. `[cr SKR]` is
the version that works. `[cr QTX]` does not start. `--help` shows all options.

The pilot's log that the game saves goes to `$XDG_DATA_HOME/f29-retaliator`; the
original image is not modified.

## Controls

Click into the window to let the game have the mouse, which the menus need.
**F12** (Start on the gamepad) opens the port's menu, with savestates and
settings, and releases the mouse. F11 toggles full screen.

For a quick start: type a name, Return, 1 (theatre), 6 (Zulu alert).

| | Keyboard | Gamepad |
|---|---|---|
| fly | cursor keys | left stick |
| fire | Space, right Ctrl | A, right trigger |
| throttle | - and = | LB, RB |
| afterburner | 8 | Y |
| next weapon | Return | B |
| lock target, release it | T, X | X, - |
| brakes, flaps, gear | B, F, G | left trigger, left stick button, Back |
| chaff, flare | keypad 0 and . | -, right stick button |
| front, back, left, right | F1, F2, F3, F4 | D-pad up, down, left, right |
| no cockpit, look up | 6, 7 | |
| outside views | F5, F6, F9, F10, 4 | |
| missile (after firing one) | 5 | |
| cockpit displays | 1, 2, 3; C all | |
| radar range, HUD, stealth | R, H, S | |
| level the plane | Home (Help) | |
| 3D detail | D | |
| joystick, mouse, keyboard | J, M, K | |
| pause | P | |
| eject | Escape twice; Q ends a mission on the runway | |

"3D scenes" in the port's menu draws the view out of the cockpit and the outside
views at the resolution of the window, with OpenGL 3.3 (without it, at 4 times the
original resolution). Cockpit, HUD and menus stay as they are. Then there are two
more choices:

- "Motion": smooth moves everything between the game's steps, of which there are
  only about 7 to 17 per second. The view is up to one step
  behind. The plane turns as exactly as the game calculates it, instead of in
  whole degrees. With OpenGL there are as many pictures as the monitor shows.
- "View distance": how far away objects on the ground appear and get their details,
  up to 8 times as far as in the original. This changes only the picture.

"Processor" in the port's menu makes the picture smoother, but the whole game
faster too: it moves everything by one step per picture.
