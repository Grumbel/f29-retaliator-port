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

The names A, B, X and Y below are the Xbox arrangement. A PlayStation pad
shows Cross, Circle, Square and Triangle, and a Nintendo pad swaps the
letters. The card drawn around the screen uses whichever the pad reports.

| | Keyboard | Gamepad |
|---|---|---|
| fly | cursor keys | left stick |
| throttle | - and = | right stick up and down |
| fire | Space, right Ctrl | right trigger, A |
| next weapon | Return | B |
| lock a target | T | X |
| drop the lock | X | Y |
| brakes, flaps, gear | B, F, G | D-pad up, left, down |
| level the plane | Home (Help) | D-pad right |
| chaff, flare | keypad 0 and . | left and right stick buttons |
| displays 1, 2, 3 | 1, 2, 3 | RB + D-pad left, up, right |
| stealth | S | RB + D-pad down |
| afterburner | 8 | LB + A |
| radar range | R | LB + B |
| cockpit front, rear, left, right | F1, F2, F3, F4 | LB + X cycles them |
| HUD | H | LB + Y |
| no cockpit, look up | 6, 7 | |
| outside views | F5, F6, F9, F10, 4 | |
| missile (after firing one) | 5 | |
| all three displays | C | |
| 3D detail | D | |
| joystick, mouse, keyboard | J, M, K | |
| pause | P | |
| eject | Escape twice; Q ends a mission on the runway | |

"3D scenes" in the port's menu draws the view out of the cockpit and the outside
views at the resolution of the window, with OpenGL 3.3 (without it, at 4 times the
original resolution). HUD and menus stay as they are. Then there are more choices:

- "Motion": smooth moves everything between the game's steps, of which there are
  only about 7 to 17 per second. The view is up to one step
  behind. The plane turns as exactly as the game calculates it, instead of in
  whole degrees. With OpenGL there are as many pictures as the monitor shows.
- "View distance": how far away objects on the ground appear and get their details,
  up to 8 times as far as in the original. This changes only the picture.
- "Cockpit" (with OpenGL): 3D replaces the painted cockpit with the one made for VR
  (see [docs/vr.md](docs/vr.md)), with working displays, stick and levers. Hold the
  right mouse button, or the left trigger and use the right stick, to look around;
  let go to look ahead again. F2, F3 and F4 still show the original pictures.

"Processor" in the port's menu makes the picture smoother, but the whole game
faster too: it moves everything by one step per picture.
