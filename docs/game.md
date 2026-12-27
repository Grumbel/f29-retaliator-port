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
