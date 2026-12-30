<!-- SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com> -->
<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Keyboard and joystick

Addresses are those of `[cr SKR]` in flight. A raw code is the Amiga key number
(bit 7 set means the key went up). The port's `src/keymap.hpp` sends the same
numbers from a US keyboard, and `src/input.hpp` also drives the joystick.

## Flight keys

The interrupt at `$1760e` stores the event at `$17730`, the last key that went
down at `$17731`, and one byte per raw code at `$1837e`: `1` while held, `$ff`
once released. `$18340` runs on the way down, for raw codes `$00` to `$67`,
through the longword table at `$183ea`. Any release clears the fire word at
`$10c4c`.

Every game step, `$182bc` calls the handler again while these are held: the
cursor keys, `-`, `=` and Space. Everything else happens once per press.

`$17e40` chooses how the plane is steered: `0` joystick (J), `1` mouse (M),
`2` keyboard (K). Keyboard mode reads the words the cursor keys write.
Joystick and mouse mode ignore those words and read the stick instead.

### Steering

| Key | Raw | What it does |
|---|---|---|
| cursor up, down | `$4c`, `$4d` | pitch. Up writes `$11be8` = `-1`, down writes `+1`. The step at `$1331e` adds 4 to the pitch rate `$13410`, or takes 4 away, and stops at 20 and -20 |
| cursor left, right | `$4f`, `$4e` | roll. Left writes `$11bea` = `-1`, right writes `+1`. The same step adds or takes 1 from the roll rate `$1340e`, and stops at 10 and -10 |
| Help | `$5f` | levels the aeroplane: clears the rates and the angles, and puts the stick position back to centre (`$17e4c` = `$7f`, `$17e50` = `$64`) |

Help is the key the port binds to Home.

### Engines

The throttle is `$13112`, from 0 to 500 (`$1f4`).

| Key | Raw | What it does |
|---|---|---|
| `-` | `$0b` | throttle down 5, and clears the afterburner. Repeats while held |
| `=` | `$0c` | throttle up 5, and clears the afterburner. Repeats while held |
| keypad `-` | `$4a` | the same step down, once per press |
| keypad `+` | `$5e` | the same step up, once per press |
| `8` | `$08` | afterburner (`$11ae8`). Each step adds 5 until the throttle is 500, then clears it. Ignored when `$11ad4` is negative or `$13114` is 0 |
| keypad `*` | `$5d` | same as `8` |

### Weapons

| Key | Raw | What it does |
|---|---|---|
| Space | `$40` | fire. Sets `$10c4c` and is cleared on release |
| Return | `$44` | drops the lock, then steps `$11b00` to the next loaded weapon (the counts are at `$11b02`) |
| T | `$14` | locks a target for the current weapon (`$1ffba` writes `$200aa`) |
| X, Delete | `$32`, `$46` | drops the lock |
| keypad `0` | `$0f` | chaff, if any remain (`$11b18`, handler `$218d8`) |
| keypad `.` | `$3c` | flare, if any remain (`$11b1a`, handler `$21b94`) |

### The aircraft

| Key | Raw | What it does |
|---|---|---|
| B | `$35` | brakes, when `$11aca` allows it. On sets `$13122` and `$13124` |
| F | `$23` | flaps, when `$11acc` allows it. On sets `$13126` |
| G | `$24` | landing gear, when `$11ace` allows it. Turns the gear bit at `$12ac2+$39` on or off |
| S | `$21` | stealth. Toggles `$11aea`; while that word is set, the weapon path at `$14ea0` does not run |
| H | `$25` | HUD. Toggles `$16c10`; while it is 0 the HUD draw at `$162be` returns |
| D | `$22` | how much of the world is drawn. Toggles `$11ac0` and sets `$88f8` to `$2000` or `$1770`; that word is passed into the view setup at `$15764` |
| R | `$13` | radar range `$11ae0`. The settings are 7, 8, 9 and 10; each press takes the previous one, and 7 wraps to 10 |
| P | `$19` | pauses. The loop at `$187b6` waits until P is pressed again |
| Escape | `$45` | eject. The first press sets `$11ac8` to 20 steps and clears the three displays. A second press while that word is still set selects view 4 and leaves the aircraft (`$18b02`) |
| C | `$33` | toggles `$11a18`. One way clears stealth and sets `$11bfa` and `$11bfc`. The other redraws all three displays and sets their mode numbers to `-1` |
| E | `$12` | toggles `$11a14`, posts message `$2c` or `$2d`, and sets `$2206e` to `$c8` or `$190`. What that changes in the air is not known; in Zulu alert it has no visible effect |

Q does nothing in the air (its handler is `rts`). After the landing, the text
"PRESS Q KEY TO QUIT MISSION" and "WELL DONE. PRESS Q TO END MISSION" is
followed by the test at `$2e9f6`: Q sets `$11bf2` to 20, which ends the mission.

### Displays

Keys `1`, `2` and `3` step the three cockpit displays. The mode words are
`$119bc` (keeps 0 to 3), `$119be` (0 to 4) and `$119c0` (0 to 3). Each press
redraws that display (`$18fb8`, `$18fc4`, `$18fd0`).

### Views

`$11abe` is the view and `$11ac4` is which way the cockpit looks. The outside
views also toggle `$11ac2` each time they are selected; that word is what the
view routines at `$12ce4` test, so pressing the same view key again changes the
overlay on that view. A full turn of these angles is `$1000`.

| Key | Raw | `$11abe` | `$11ac4` | View |
|---|---|---|---|---|
| F1 | `$50` | 0 | 0 | cockpit, ahead |
| F2 | `$51` | 0 | 2 | cockpit, behind (`$800`, a half turn) |
| F3 | `$52` | 0 | 3 | cockpit, left: a quarter turn added to `$119e6` |
| F4 | `$53` | 0 | 1 | cockpit, right: a quarter turn taken from `$119e6` |
| F5 | `$54` | 1 | | outside |
| F6 | `$55` | 5 | | outside |
| F9 | `$58` | 3 | | outside |
| F10 | `$59` | 2 | | outside |
| `4` | `$04` | 7 | | outside |
| `5` | `$05` | 8 | | the missile, after one has been fired |
| `6` | `$06` | 6 | | ahead with no cockpit |
| `7`, keypad `7` | `$07`, `$3d` | 9 | | looking up |

F7 (`$56`) and F8 (`$57`) move the camera in an outside view. On views 1 and 7
they change `$12c12` by 100 (F7 while it is above 800, F8 up to 20000). On the
other views they change `$12c0c` by 20 (F7 while it is above 140, F8 up to
1000). `$12c0c` is how far that camera sits from the aircraft (`$12800`). In
the cockpit neither key shows a change.

### Cheat keys

Both of these run only when `$1e9e8` is set. How that word is set is not known.

| Key | Raw | What it does |
|---|---|---|
| keypad Enter | `$43` | sets `$11bf2` to 20, the same end state as Q. This is the auto-land |
| `/` | `$3a` | toggles `$17b92`. While set, joystick port 1 is read as well: up and down add or take 30 from the throttle (`$10c5a`, `$10c5c` at `$132d6`) and also write the pitch word |

### Keys that do nothing in flight

The table points these at `rts`, or at a branch that only reaches `rts`:

`` ` ``, `9`, `0`, `\`, Q, W, Y, U, I, O, `[`, `]`, A, L, `;`, `'`, Z, V, N,
`,`, `.`, keypad `1` to `6`, keypad `8`, keypad `9`, both Shifts, Caps Lock,
Ctrl, both Alts, both Amiga keys. The same for the raw codes that have no key
(`$0e`, `$1c`, `$2b`, `$2c`, `$3b`, `$47` to `$49`, `$4b`, `$5a`, `$5b`).

There is code at `$187dc`, just after A's branch, that nothing calls.

## Joystick

Joystick mode (`$17e40` = 0) reads port 2, `$dff00c`, at `$17ab6`.

| Direction | Hardware | Same as |
|---|---|---|
| right | bit 1 | cursor right |
| left | bit 9 | cursor left |
| up | bit 9 xor bit 8 | cursor up |
| down | bit 1 xor bit 0 | cursor down |
| fire | `$bfe001` bit 7 low | Space. Sets `$10c4c` |

Holding a direction also walks the stick position: heading `$17e4c` from 0 to
319, pitch `$17e50` from 0 to 199. The control routine for this mode is
`$1325a`, which reads the direction bits packed at `$17e52`. The on-screen
pointer is drawn from the same position. Help recentres it.

Port 2's second button (`$dff016` bit 14) is never read. Port 1 is read only
while the cheat word `$17b92` is set, as described above. Its fire button is
`$bfe001` bit 6, stored at `$10c58`.

While `$11ac6` is set (the aircraft has been left), the stick is not read.

## Mouse

Mouse mode reads port 1, `$dff00a`, at `$17c2c`. The movement since last time
is kept, divided by 4, and added to the stick position (`$17e4c` runs from 0
to 319, `$17e50` from 0 to 199). The control routine `$13390` steers toward
that position. The roll command and the pitch command are each at most 10
either way.

| Button | Hardware | What it does |
|---|---|---|
| left | `$bfe001` bit 6 low | fire, `$10c4c` |
| right | `$dff016` bit 10 low | `$10c56` |

`$10c56` is the button the weapons screen calls the right button ("RIGHT
BUTTON TO DESELECT WEAPON", "LEFT BUTTON TO SELECT WEAPON"). The hit test at
`$1e9fa` accepts either button.

## Menus

Before the flight interrupt is installed, `$26de` translates the raw code
through the table at `$2756` and queues the byte at `$27d6` (32 bytes, read at
`$28fc`). A zero is not queued, so Shift, Ctrl, Alt and the Amiga keys produce
nothing. The letters are already capitals. The flight interrupt replaces this
one; name entry and the theatre menus are this queue.

| Raw key | Byte queued |
|---|---|
| `` ` `` | `'` |
| `1` to `0`, `-`, `=` | those characters |
| `\` | `\` |
| QWERTY row, ASDF row, ZXCV row | the capital letter |
| `[` `]` `;` `'` `,` `.` `/` | `[` `]` `;` `#` `,` `.` `/` |
| keypad `0` to `9` | the digit |
| keypad `-` `+` `*` `/` | `-` `+` `*` `/` |
| Space | space |
| Backspace, Tab | `$08`, `$09` |
| Return, keypad Enter | `$0d` |
| Escape | `$1b` |
| Delete | `$7f` |
| cursor up, down, right, left | `$8c`, `$8d`, `$8e`, `$8f` |
| F1 to F10 | `$81` to `$8a` |
| Help | `$8b` |

From the enrolment screen: type the name, Return, then the number of the
theatre and the number of the mission. Zulu alert is `6`.

## What the port adds

Cursor keys are sent as those raw keys and, at the same time, as the joystick.
Right Ctrl is only the joystick fire (it has no raw code). The port drops a
direction when both of a pair are held. F12, or Start or Guide on a gamepad,
opens the port's menu and releases the mouse; click the window to give the
mouse back. F11, or Alt+Return, toggles full screen, and Alt+G switches the 3D
scenes. None of those reaches the game. The DOS version has views on F11 and F12, so
there they belong to the game, and the menu is on Ctrl+F12.

While the menu is open the game waits. The emulated screen stays at the top of
the window, and a card fills the left of the window, the right of it, and the
bottom. The card is the control
list and a short version of takeoff, landing and fighting, from the manual
(thrust, the speeds that damage the gear and the flaps, chaff, flares, stealth,
Zulu alert). Face buttons are drawn from `SDL_GetGamepadButtonLabel` and the
shoulders from `SDL_GetGamepadType`, so an Xbox pad shows A/B/X/Y and LB/RB,
a PlayStation pad the shapes and L1/R1, and a Nintendo pad that family's letters.

The left stick is the joystick. The right stick's vertical axis holds `-` or
`=` (the keys the game repeats every step). Inside 10000 of centre it does
nothing; further out, the key is held for more of each four frames, and past
26000 it is held the whole time. Up is more thrust. This is not the port-1
cheat: that stick also writes the pitch word. The right stick's horizontal
axis is not used. The right trigger is the joystick fire, with the same
hysteresis as before.

With the 3D cockpit on a monitor, the left trigger makes the right stick turn the
head instead of moving the throttle, and the right mouse button does the same with
the mouse. Neither reaches the game then. Letting go looks ahead again. Without
that cockpit the left trigger is not used.

RB is the shift and sends no key by itself. It counts only when
it is already held and the other button then goes down. Letting the shift go,
or pressing it while the other button is held, does not change that button.

RB and the west button walk the cockpit views. Each press sends the next of
F1, F2, F3 and F4, and then F1 again.

The letters below are the Xbox arrangement. On a PlayStation pad the same
positions are Cross, Circle, Square and Triangle. On a Nintendo pad the south
button is labelled B and the east button A, and the other two are swapped as
well. The card shows the label of the connected pad. The binding is by
position, not by that label.

| Gamepad | Sends |
|---|---|
| A (south), right trigger | joystick fire |
| B (east) | Return, next weapon |
| X (west) | T, lock a target |
| Y (north) | X, drop the lock |
| D-pad up, left, down | B brakes, F flaps, G gear |
| D-pad right | Help (Home), level the wings |
| LB, right stick button | keypad `.`, flare |
| RB + LB, left stick button | keypad `0`, chaff |
| Back | P, pause |
| RB + Back | Escape, twice to eject |
| right stick up, down | `=` and `-`, throttle |
| RB + D-pad left, up, right | `1`, `2`, `3`, the three displays |
| RB + D-pad down | S, stealth |
| RB + A, B, Y | `8` afterburner, R radar range, H HUD |
| RB + X | F1, then F2, F3, F4, then F1 |

In the port's own menu the left stick and the D-pad move, the south button
selects, the east button goes back and the west button deletes.
