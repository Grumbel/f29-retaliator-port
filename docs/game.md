# The game

Addresses are those of `[cr SKR]` in flight.

## Disk

One disk with standard AmigaDOS tracks. The boot block (1) loads $400 to $30000
and calls it: a picture of the group that copied the disk, waits for the mouse;
the boot stub replaces it by RTS. (2) loads $17200 bytes from $79000 to $30000,
which unpack themselves. The pilot's log is written to tracks 158 and 159.

`[cr QTX]` hangs with a red screen in its own loader, and is only disk 1 of 2.

## Input

The keys, the joystick and the mouse are listed in [controls.md](controls.md).

- $26de: keyboard interrupt in the menus: characters, table $2756, queue $27d6
- $1760e: the one in flight: raw key in $17730 (event), $17731 (last one held),
  and by raw key at $1837e: 1 down, $ff up
- $18340: handles the event; table of routines by raw key at $183ea
- $17e40: 0 joystick (J), 1 mouse (M), 2 keyboard (K)
- $17ab6 joystick, $17c2c mouse: counts are divided by 4, difference as a signed
  byte. Results in $10c4c (fire, up, down, left, right, second button)
- Cheat mode (keypad Enter lands; / uses port 1 as second joystick for the
  throttle): $1e9e8. How it is turned on is not known.
- E toggles $11a14; purpose not known.

## Flight

- The main loop runs from $80ce to the branch at $84a8. It takes one step per
  picture, about 12 per second on an Amiga 500.
  Nothing measures time, so a faster processor makes the game faster
- $13112.w: throttle, 0 to 500; $11ae8: afterburner
- $11abe.w: view, 0 is the cockpit
- $13128.w: load in tenths of a g; $13142.w: airspeed in knots; $13136.w: stall
- $2b50e plays sound d0 on channel d1: 1 switch, 2 cannon, 3 explosion, 4 missile
  launched, 5 threat. $24be2 starts an explosion at d1, d2, d3
- $11b00.w: weapon, $11b02: which there are, $11b18 chaff, $11b1a flares
- $200aa.l: locked target; $119c8: position of the plane

## 3D engine

See [the shared engine investigation](rendering.md) for the disk formats,
model programs, draw order, projection checks and OpenGL integration points.

RoboCop 3 has a later version of the same one; about 9 KB of code and tables are
identical (also the floppy and keyboard routines). Address there in brackets:

- $a764 walks the depth-sorted tree at $a6ce. Nodes hold the next and child
  links at +4 and +8, position at +$e (3 longs) and draw routine at +$30.
- $8904: rotation matrix from three angles, 1.15 fixed point [$7a99c]
- $ac76: fills a polygon from a table of spans with the CPU, one routine for each
  colour [$9f64]
- $190f6: plots a pixel, one routine for each colour [$11f00]
- $10ab8: line offsets, y * 40 [$ff30]

## Display

320x200, DIWSTRT $2c81, DIWSTOP $f4c1; 5 bitplanes in menus and cockpit, $1f40
bytes each.

## The DOS version

`RETAL.00` and `RETAL.01` hold the data, the `.EXE` file the program and `RETAL.LOG`
the pilots. The port loads the program at $810:0 and answers its calls to BIOS and DOS
itself. It draws in mode $0D (320x200, 16 colours, three pages) and plays music on an
AdLib card, which it finds by the card's timers: they must run at the right speed
compared to accesses to the ports, or there is no sound.
In flight it uses the speaker. After an effect that stays on with a count of 8, 149 kHz,
which cannot be heard.

All effects on the speaker go through the sound driver at segment $5C62 (called through
the pointer at [fc14], AH is the function). $10 starts effect AL on channel DL, at
$5C62:0C92; 0 ends it. $11 ends all, $12 asks which one is on, $14 switches the speaker
([0E62]; for a pause and with Q), $15 sets the pitch of a channel, $16 the speed of the
beep. The driver runs about 505 times per second. Its two channels are at [0E2A] (engine
and explosions) and [0E43] (all others; it is heard if both play), 25 bytes each: +2
number of the effect, +0D speed, +12 pitch. The effects are at [0E77], 24 bytes each:

| | Effect | | Effect |
|---|---|---|---|
| 1 | wind, engine off or on a parachute | 18 | target locked |
| 2, 3 | engine from outside, from inside | 19 | cannon |
| 4 | threat: faster the better an enemy aims | 20 | chaff, flare |
| 5 | autopilot is on | 21 | missile launched |
| 6 to 13 | explosion, far to near | 22, 23 | head to head: the opponent scores |
| 14 | stall | 24, 25 | head to head: you score |
| 15 | switch | 26 | touchdown |
| 16 | key | 27 | "EJECT" |
| 17 | weapon selected | 28, 29, 30 | mission ends: crash, nuked, other |

What 4, 6 to 12, 18 and 22 to 26 are is known from the code only.
Q goes from effects without the engine, as the game starts, to none, to all.
`src/pc/effects.*` watches $5C62:0C92 and plays the new effects of `src/pc/synth.cpp`.
The number of an explosion is 13 less its distance / 64; small ones count as farther away.

- Any answer to the question about the manual is accepted in the version tested.
- Main menu: 1 enrol, 2 theatre, 3 plane, 4 armament, 5 pilots, 6 Zulu alert,
  7 mission control, 8 head to head, Escape saves the log and quits.
- Both planes have the same cockpit; [edc5] is 0 for the F-22 and 4 for the F-29.
- [b43a] throttle, 0 to 500; [fb3a] bit 1 afterburner; [ff7d], [ff7e], [ff7f] bit 1
  brakes, flaps, gear (7: out, but damaged by the speed); [ae68] airspeed in 1/8 knots; [ab64] load in tenths of a g (byte);
  [5115] altitude in 4 feet, 20 more than on the HUD; [3984] to [398f] position of the plane;
  after a crash and in the menus it stands still, but speed and altitude stay;
  [fb3a] bit $10 on the ground; [af81] bit 8 stall; [fb3b] bits $a0 damage; [4e82], [51b3] pitch and roll of the stick; [f895] time.
