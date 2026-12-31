<!-- SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com> -->
<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# f29rx

f29rx is a port of the game *F-29 Retaliator* (Digital Image Design/Ocean, 1990)
to Linux, Windows, the R36S handheld and the browser. It runs the original code of
the Amiga version, on an emulated 68000 and custom chips, or of the DOS version, on
an emulated 80286 with VGA and AdLib; picture, sound and input go through SDL3.
The 3D scenes can also be drawn smoothly at the resolution of the window, with a 3D
cockpit, and in VR.

Downloads and the browser version: <https://f29rx.github.io/>

No Kickstart ROM, BIOS or DOS is needed, but the game is. It is not part of this
repository and must not be committed. It is sold on Steam:
<https://store.steampowered.com/app/1302270/F29_Retaliator/>

## Run

    nix run github:f29rx/f29rx -- "F-29 Retaliator (1990)(Ocean)[cr SKR].adf"

or `nix run . -- DISK` in a checkout, or, with SDL3 and zlib installed
(`nix develop` provides them, and the OpenXR loader for VR):

    cmake -B build && cmake --build build
    build/f29rx DISK

Without DISK, f29rx looks in the current directory, then asks for the game in a
window and remembers it. `$F29RX_DATA` can name it as well.

In `nix develop`, `f29rx-build` builds, `f29rx-run` builds and starts it and `f29rx-run-gdb` does so in
the debugger; the files go to `/tmp/f29rx-build` or `$F29RX_BUILD_DIR`.

DISK is an ADF image, a ZIP file with it inside, or a directory. For the DOS
version it is the directory with `RETAL.00`, `RETAL.01` and the `.EXE` file, not
packed. Without DISK, a game in the current directory is used; if there is none, a
window says so. If both versions are found, `--amiga` and `--dos` choose one.
`[cr SKR]` is the version that works. `[cr QTX]` does not start. `--help` shows
all options.

The pilot's log that the game saves and the savestates go to
`$XDG_STATE_HOME/f29rx` (`~/.local/state/f29rx`), settings to
`$XDG_CONFIG_HOME/f29rx`; the original image is not modified. The menu
lists only the savestates of the version that is running. On Windows they are in
`%APPDATA%\f29rx\{state,config}`. `--state-dir` and `--config-dir` choose others,
a directory `userdata` next to the program takes everything, and `--show-paths`
prints them.
At the start, f29rx prints its version, the game it has found and all these paths.

`f29rx --vr DISK` plays in an OpenXR headset, see [docs/vr.md](docs/vr.md).

## Other systems

| | Build | Result |
|---|---|---|
| Windows, x86-64 | `nix build .#f29rx-win64-zip` | ZIP file with `f29rx.exe`; `nix run .#f29rx-win64` starts it in Wine |
| R36S and other PortMaster handhelds, ARM64 | `nix build .#f29rx-r36s-portmaster-zip` | `f29rx.zip` for PortMaster, see [mk/r36s](mk/r36s/README.md) |
| Browser, WebAssembly | `nix build .#f29rx-wasm` | a directory; `nix run .#f29rx-wasm` serves and opens it |

`nix flake check` builds all of them. The version is in `VERSION`; Nix appends
`.<commit count>+g<short hash>` to a `-dev` version.

## Controls

Click into the window to let the game have the mouse, which the menus need.
**F12** (Start on the gamepad) opens the port's menu, with savestates and
settings, and releases the mouse. F11 or Alt+Return toggles full screen, and Alt+G
switches between new and original 3D scenes. The DOS version uses F11 and F12 itself:
there the menu is on Ctrl+F12, and full screen only on Alt+Return.

For a quick start: type a name, Return, 1 (theatre), 6 (Zulu alert).

The names A, B, X and Y below are the Xbox arrangement. A PlayStation pad
shows Cross, Circle, Square and Triangle, and a Nintendo pad swaps the
letters. The card drawn around the screen uses whichever the pad reports.

The DOS version has the same keys, except those in brackets.

| | Keyboard | Gamepad |
|---|---|---|
| fly | cursor keys | left stick |
| throttle | - and = | right stick up and down |
| fire | Space, right Ctrl | right trigger, A |
| next weapon | Return | B |
| lock a target | T | X |
| drop the lock | X [Backspace] | Y |
| brakes, flaps, gear | B, F, G | D-pad up, left, down |
| level the plane | Home (Help) [A: autopilot] | D-pad right |
| flare | keypad . [V] | LB, right stick button |
| chaff | keypad 0 [C] | RB + LB, left stick button |
| displays 1, 2, 3 | 1, 2, 3 | RB + D-pad left, up, right |
| stealth | S | RB + D-pad down |
| afterburner | 8 [Z] | RB + A |
| radar range | R | RB + B |
| cockpit front, rear, left, right | F1, F2, F3, F4 | RB + X cycles them |
| HUD | H | RB + Y |
| no cockpit, look up | 6, 7 | |
| outside views | F5, F6, F9, F10, 4 | |
| pause, Escape (twice: eject) | P, Escape | Back, RB + Back |
| missile (after firing one) | 5 | |
| all three displays | C | |
| 3D detail | D | |
| joystick, mouse, keyboard | J, M, K | |
| pause | P | |
| eject | Escape twice; Q ends a mission on the runway | |

The port draws the view out of the cockpit and the outside
views at the resolution of the window, with OpenGL 3.3 (without it, at 4 times the
original resolution). HUD and menus stay as they are.
"3D scenes: original" in the menu, Alt+G and `--original` bring the original's back.
These are the choices with the new ones:

- "Motion": smooth moves everything between the game's steps, of which there are
  only about 7 to 17 per second. The view is up to one step
  behind. The plane turns as exactly as the game calculates it, instead of in
  whole degrees. With OpenGL there are as many pictures as the monitor shows.
- "View distance": how far away objects on the ground appear and get their details,
  up to 8 times as far as in the original. This changes only the picture.
- "Ground specks": dots on the ground that show how fast the plane flies. They get
  fewer with height, are white on water, and are gone at 7000 feet.
- "Cockpit" (with OpenGL): 3D, the default, replaces the painted cockpit with the one made for VR
  (see [docs/vr.md](docs/vr.md)), with working displays, stick and levers. Hold the
  right mouse button, or the left trigger and use the right stick, to look around;
  let go to look ahead again. F2, F3 and F4 still show the original pictures.
  It fills the whole window, and a wider one shows more at the sides.
- "Field of view" (with the 3D cockpit): 60 to 120 degrees, measured across a 16:9
  window. Below 90 the displays are partly out of view.
- "G-forces and shaking" (with the 3D cockpit): hard turns press you into the seat,
  acceleration pushes you back and braking throws you ahead. The cockpit shakes with
  the afterburner, cannon, missile launches, near explosions, damage, a stall and
  on the ground. In VR it is off at first, as it can make sick, and never turns the view.

"Sound..." in the menu has the volume of everything and, in the DOS version, of the
music, engine, wind, weapons and explosions, and cockpit and warnings.
"Sound effects" there chooses between the original ones on the PC speaker and
new ones; the music stays. The engine is only heard after pressing Q twice: Q goes
through effects without the engine, none, and all. The wind does not depend on the engine. The new engine follows throttle,
afterburner and airspeed, and the wind gets much louder and brighter with speed, and louder in hard turns.
In the cockpit all that comes from outside is muffled; the outside views have the full blast.
The wind gets weaker with altitude and is loudest just above the ground.
Gear, flaps and brakes are heard when they move and, in the air stream, as long as they are out. To use other sounds, put WAV files
into `$XDG_DATA_HOME/f29rx/sounds`, for example `cannon.wav`; the names are in
`src/pc/effects.cpp`, and `build/effects_test DIRECTORY` writes the built-in ones.
Files for the engines, the afterburner, the wind and `eject-alarm` are repeated; those
for the engines are played faster with more throttle and speed.

"Processor" in the port's menu makes the picture smoother, but the whole game
faster too: it moves everything by one step per picture.

## Head to Head (DOS)

Two copies of the DOS version can play Head to Head over TCP as a null-modem
connection (Linux, Windows and R36S; not in the browser build):

    # Player 1 (host)
    f29rx --dos --com-listen 5000 Retal

    # Player 2 (client)
    f29rx --dos --com-connect <host>:5000 Retal

In both games, press `8` (Head to Head), then `F2`, `F3` (COM 3) and `F4`
(9600 baud). The choice is saved in `RETAL.LOG`. No modem setup (`F4`-`F6`) is
needed; once connected, either player presses `F1` to start (if it times out
after about 0.35 s, press `F1` again).

`--com N` chooses COM 1 to 4. It defaults to COM 3 so the game's boot-time
serial mouse probe on COM 1 and COM 2 does not attach to the link. Use `--com 1`
or `--com 2` only if you want that port explicitly.

## Website

The page at <https://f29rx.github.io/> is in `website/`, and `nix/site.nix` puts it
together with the downloads. `nix run .#site-serve` shows it locally, with every
download built from the checkout.

On each push to `master`, `.github/workflows/artifacts.yml` builds the downloads,
puts them on the `continuous` release and starts the deployment in
[f29rx/f29rx.github.io](https://github.com/f29rx/f29rx.github.io). A build that
fails keeps its previous download. Starting the deployment needs the secret
`SITE_DISPATCH_TOKEN`, a fine-grained token for that repository with "Actions: read
and write"; without it the page is updated nightly.

## Licence

GPL-3.0-or-later. `third_party/nuked-opl3`, the emulated AdLib chip, is by
Nuke.YKT and under the LGPL 2.1 or later. *F-29 Retaliator* itself belongs to its owners.
