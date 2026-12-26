<!-- SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com> -->
<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Digital Image Design's Amiga 3D engine

**Start at the model interpreter for a higher-resolution renderer.** The
games already choose objects, distance levels, visibility branches and draw
order. At the interpreter we still have the original vertices, the actual
transform and the selected line or fill style. By the time the Amiga displays
the bitplanes, all that remains is a composite of the scene and instruments.

Studied F-29 SKR (ADF CRC32 91e9e134) and RoboCop 3 FLT (b0052a69,
c3461fd4, 812f2581) with the two ports. Addresses with a dollar sign are
hexadecimal. Disk offsets refer to uncompressed ADFs. Code addresses refer to
RAM **during gameplay**. Both games reuse memory. Numbers in data structures
are big-endian unless specified. A word is 16 bits and a long is 32 bits.

## Reproduce the investigation

Run these from the F-29 checkout. The Python tools need Python 3.10 or later
and only the standard library. The trace uses the same emulator library as
each port. Keep disk images, reports with geometry and run output outside git.

```sh
f29=$(realpath ../*.adf)
rc=$HOME/projects/robocop3/trunk/robocop3-port
disk_a=$(realpath "$rc"/../Robocop*FLT?\(Disk\ 1*3\).zip)
disk_b=$(realpath "$rc"/../Robocop*FLT?\(Disk\ 2*3\).zip)
out=$(mktemp -d)
cmake -B build && cmake --build build
tests/smoke.sh "$f29" "$out/f"
"$rc/tests/smoke.sh" "$rc/.." "$out/r"

python3 tools/did_assets.py f29 "$f29" --names-from "$out/f/theatre1/turn.ram"
python3 tools/did_assets.py rc3 "$disk_a" --names-from "$out/r/mission1/aim.ram"
python3 tools/did_models.py f29 "$f29" WORLDAME.DAT > "$out/world.json"
python3 tools/did_models.py f29 "$f29" SWAPATF.3D > "$out/plane.json"
python3 tools/did_models.py rc3 "$disk_a" OCP.COR > "$out/room.json"
python3 tools/did_models.py rc3 "$disk_b" DRIVING3.DAT > "$out/roads.json"
```

The catalogue exits 1 if a stream fails. Expect **one** failure on SKR, the
overwritten CODE entry described below. A name is a candidate matching the
loader key. The scanner uses strings in expanded files, numbered mission
names and optionally RAM. A question mark means no candidate was found.
A key match alone cannot prove a name. The model reader takes an exact
case-sensitive name, even if it was absent in the catalogue.

The JSON uses byte offsets in the expanded resource, zero-based indices,
and signed local XYZ triples. Each level either references a mesh by offset
or selects a distant point. Commands are sorted by address. To replay them,
start at the first command and follow the branches and calls. Rendering every
listed polygon would draw mutually exclusive surfaces. For example, some
mission shapes have unused faces past a return with out-of-range references.

### Compare a native transform to the 68000

```sh
cat > "$out/outside.txt" <<EOF2
0 load $out/f/theatre1/on.state
5 key F5
80 save $out/outside.state
81 quit
EOF2
build/f29-retaliator --headless --no-save --script "$out/outside.txt" "$f29"
build/did_trace "$f29" "$out/outside.state" > "$out/f.trace"

# Build the same observer against the other port's machine and state format.
# Run in nix develop with both ports built.
g++ -std=c++20 -O2 -I"$rc/src" tools/did_trace.cpp "$rc/build/libamiga.a" \
    $(pkg-config --cflags --libs zlib) -o "$out/rc-trace"
"$out/rc-trace" "$rc/.." "$out/r/mission1/on.state" > "$out/r.trace"
```

The observer runs 50 PAL frames from an in-game state. It samples the
matrix and translation on entry, computes the native result independently
and checks every word of each completed batch before the guest reuses its
scratch buffer. It exits unsuccessfully on mismatch or no complete batches.
A cockpit looking at distant points can have no batches. Use F5 to put the
player model in view. The window can begin or end inside a draw.

After the disk selection messages, the trace has these records in execution
order. Addresses and opcodes are hex, other fields decimal.

| Record | Fields |
|---|---|
| tree | Video frame at start of traversal, relative to load |
| object | Node, model pointer, draw routine |
| vertices | Transform PC, first XYZ address, count, screen centre X/Y, nine row-major matrix words, three translation longs |
| op | Dispatch PC, address of opcode, runtime opcode |
| fill | CPU fill routine, first Y, successive inclusive left,right pairs |

A tree can span several video frames. Multiple spans on a row usually
belong to different polygons. The fill trace covers the polygon scan converters.
Lines, circles, points, sky, sprites and cockpit updates need separate handling.

## Disk format

Both loaders copy $c00 bytes at $2c00 (track 2) and search up to 255 entries.
D1 points to a zero-terminated name and D2 to the destination at F-29 $1608
or RoboCop $864. The directory has no filenames, absolute offsets or sector
padding. Add the sizes of preceding entries to the start of the data.

| | F-29 | RoboCop 3 |
|---|---|---|
| Directory in RAM | $808 | $3078 |
| Name loop / lookup | $176c / $17a0 | $d78 / $dac |
| Entry longs | key, packed bytes | key, packed bytes, advertised output bytes |
| Data start | $5200 | $5c00 |
| Unpacker | $1818 | $de8, also $108c from cache |

The key's four bytes are length, A, B and C. Start the accumulators at zero.
For byte x at zero-based index i, rotate A+x right by x bits, rotate B XOR x
left by one, and subtract x times (length−1−i) from C. All three are byte
operations. Case matters.

Each packed stream starts with the bytes `SSUR`. The loader assembles
little-endian longs, so the register reads `RUSS`. Next are expanded byte
count and checksum. Complement each remaining little-endian long and sum
modulo 2^32 to check it. Read these complemented words forward, most
significant bit first. Write output from the end towards the beginning.

* Read a number as a two-bit width code followed by 4, 8, 12 or 16 bits.
* A zero control bit introduces a literal count and that many eight-bit
  bytes. A copy follows immediately unless output is complete or the count
  was $ffff. A one control bit goes straight to a copy.
* A copy reads distance and length code. Copy from the already written
  side, allowing overlap. The 68000 adds two to the length **as a word**
  then uses DBF, hence `((code + 2) & 65535) + 1` bytes. In particular
  $ffff means two. Read another control bit after each copy.

On SKR, rows 140–213 repeat 66–139 exactly. The loader finds the first
match. There are 140 distinct entries and 139 valid streams. Row 64, CODE,
spans $781bc to $91b60 exclusive. The replacement boot executable at $79000
lies inside it. Use a RAM dump for code. The loader still needs the original
packed size to locate subsequent assets. RoboCop disks A/B/C have 63/67/54
valid streams. CODE on B and C expands to 500 bytes despite the directory
repeating the preceding entry's output size. Trust the stream header.

Many F-29 .RAW screens are 40,000 bytes, consistent with five consecutive
8,000-byte planes of 200 rows × 40 bytes. MASKS1.RAW is one plane in size.
RoboCop's DIDLOGO.LBM begins with 16 Amiga colour words followed by 32,000
bytes, without an IFF FORM header. MOVEFLOW.ENG contains text commands
including STAT and MISS with resource names. Extensions alone are unreliable.
RoboCop's DISK.INFO contains the shared renderer and begins with version
text 1.15. Its .3D mission modules contain executable 68000 code.

## F-29 assets

$255e2 skips eight bytes, expands three signed words to the high halves of
the camera longs at $8e04, then walks models from offset 14. Each has a
word length excluding that word. Zero ends the list. $2563a reads placements
as five words (model index, extra, X, Y, Z) until a negative index. $25654
and $256d2 subtract 32768 from unsigned X and Z, keep signed Y and shift
all three left 16. The JSON reports the integer coordinates before the shift.
Some objects get additional setup or a different routine according to model
word +30. $25744 can also adjust height.

| World | Models | Placements |
|---|---:|---:|
| WORLDAME.DAT | 58 | 222 |
| WORLDEUR.DAT | 68 | 286 |
| WORLDMID.DAT | 67 | 282 |
| WORLDPAC.DAT | 38 | 128 |

The 96 MISS*.DAT resources use the same structure. MISSZULU.DAT adds one
model and 23 placements. $12a12 loads SWAPATF.3D with ATFSHAD.3D or
SWAPFSW.3D with FSWSHAD.3D. These have a long size at +2 and the model
at +28. $12922 submits the player in outside views.

$89d6, $8a46 and $8ab6 compare signed camera depth (node +34) to six
descending thresholds stored as word pairs at model +0 through +20.
The first two select point routines from $f2b2 and $f2f2. For the other
four, add the signed displacement to the address **after** its word.
Depth above a threshold picks that level. Depth within ± the final radius
picks the nearest level with near clipping. Farther behind is discarded.
A zero vertex count falls back to a point. Otherwise a word count and
signed XYZ word triples precede a model program.

| Opcode (hex) | Operands and effect |
|---|---|
| 00 | Return |
| 04 / 08 | Relative jump / subroutine call |
| 0c / 10 | Bit number, displacement. Branch if clear / set in node +56 |
| 14 | Three references and displacement. Fast path branches on negative screen cross product |
| 18 | One reference, point bounds test |
| 1c | Line style × 8, two references |
| 20 | Fill style × 4, count, references |
| 24 | Fill style × 4, centre reference, long scale divided by depth |

References are **six times a one-based vertex number**. Displacements
are relative to the end of the instruction. Dispatch at $996a or $9a72
uses the opcode as a byte offset into four-byte branch slots.

In theatre 1 turn.ram, WORLDAME.DAT at $76410, MISSZULU.DAT at $70082
and SWAPATF.3D at $6a182 matched the expanded files byte for byte. In
the F5 trace, player node $12ac2 points at $6a19e. The 112-vertex level's
count is at file +$158, XYZ starts at $6a2dc and its first command at
$6a57c. This ties a disk model to an actual draw.

## RoboCop 3 assets

* The driving and flying worlds (DRIVING3.DAT, ROBOWLD1.DAT, WATERWLD.DAT,
  FLYING3D.DAT, FLYARCAD.DAT, FLYFLAT8.DAT) start with a $32-byte RW
  header. Each section starts with a word 6, two ASCII tag bytes and a
  word count. SH holds word-length-prefixed models. OB holds a word
  model index and three signed longs per placement. END! follows.
  Driving $1f90a, $1fc0e and $1f994 allocate, copy and instantiate them.
  DRIVING3.DAT contains 46 models and 323 placements.
* .COR rooms and CORRIDOR2 reference zero-terminated long pointer arrays
  through LEA followed by calls to $26e3a or $26e52. On disk these are
  file offsets. The routines replace the minimum depth with −2000 or
  −1960. CORRIDOR.3D uses absolute addresses based at $17000. Other
  mission code passes shapes individually to $79008, relocated to $7a3ca.
  The tool recognises these call patterns, so it only finds referenced
  shapes matching those sequences. Four empty slots in FIGHTING.3D
  are reported separately. OCPBRUM*.3 and ROCKETW*.3 are standalone models.
* Observed .IGD files start with $1020 and contain $1234 markers from
  offset 34, then a size word and model. The reader skips 80 bytes of
  metadata and optional $5678 padding between records. It leaves the
  remaining metadata and trailer uninterpreted.

A shape begins with a signed minimum depth, then parallel arrays at
+2, +18 and +34. $7a1de takes the first signed upper bound ≥ depth,
ending at $7fff. The matching type and signed displacement select the
level. Add the displacement to **its own word address**. Type 0 points
to a vertex count, signed XYZ word triples and a program. Types 2 and 3
select distant point styles. Type 1 reaches an illegal instruction here.

$7a3ca prepares the program in place. It multiplies types by four, replaces
opcodes with byte displacements from either dispatcher, scales line styles
by eight and fill styles by four, and multiplies **zero-based** vertex
indices by 18. The layout has space for both camera and screen coordinates.

| Disk (decimal) | RAM (hex) | Meaning |
|---|---|---|
| 0 | 003a | Return. Preparation continues to the $ffff sentinel |
| 1 | 037a | Style and two indices, line |
| 2 / 3 | 03ae / 03e2 | Style and three / four indices, polygon |
| 4 | 0416 | Style, count, polygon indices |
| 5 | 0346 | Style, centre index and long scale, circle |
| 7 / 8 | 006e / 00a2 | Relative jump / call |
| 9–20 | 00d6–0312 | Two-index comparisons with branch |
| 21 | 0006 | Three-index winding test with branch |
| 23 / 24 | 04b2 / 04e6 | Masked jump / call using $79098 |

Disk jump and call offsets are relative to the displacement word. For
comparisons and winding tests the preparer subtracts two so the handler
can branch after consuming it. Commands 6 and 22 are recorded as
extensions. The fast handler for 6 consumes its arguments without drawing.
Their intended effects and all comparison variants need more investigation.

In arcade mission 1 aim.ram, OCP.COR is based at $8dde6. Its tables at
+$44d2 and +$45e6 reference 68 and 11 models. All 1,427 vertices matched
the disk data and all 948 reachable opcodes matched after conversion.
The first complete object in the trace uses node $28132 and model $94a94
(file +$6cae). Its 42 vertices start at $94ac6. File +$6ddc becomes a
line at $94bc2 followed by a quad at $94bca.

## From objects to pixels

| Stage | F-29 | RoboCop 3 |
|---|---|---|
| Camera matrix, sine/cosine pairs | $8904, $e272 | $7a99c, $7909a |
| Camera matrix result | $8e10 | $79060 |
| Translate origin and rotate | $8992 | $7adfc |
| Cull and insert into tree | $a6d6 | $7ae54 |
| Root, traversal, indirect call | $a6ce, $a764, $a77c | $79084, $7aed8, $7aef6 |
| Node sort key, next, child | +12, +4, +8 | +0, +2, +6 |
| Node camera XYZ longs, model pointer | +26, +44 | +10, +22 |
| Draw choice | routine at +48 | byte +27 masked with $7c into $7af02 |
| Fast / near program | $996a / $9a72 | $7b086 / $7b5a0 |
| Fast polygon / near clip / projected polygon | $a492 / $9d0a / $a7b8 | $7bcce / $7c898 / $7bb7c |
| Viewport clip | $a1de | $7cd58 |
| Edge walker | $a5d8 | $7bdc4 |
| Polygon fill handoff | $a6cc | $7c878 or $7c850 |

**Ordering.** F-29 clears the roots at $8206 and calls the traversal at
$8232. Both engines reject objects behind or outside a coarse view volume
using the model radius. The sort key is max(abs(X), abs(Y), abs(Z)) plus
radius, using high words of camera coordinates. Larger keys go to the
child, smaller or equal to next. Visit child, draw node, then follow next.
This is painter's order with object-level sorting and explicit order within
a model. The observed paths have no per-pixel depth test.

**Transform.** The angle table uses four-byte steps, 1024 steps per turn.
With s0,c0 through s2,c2 denoting the sine and cosine of the three inputs
in register order, the shared camera matrix is approximately

```
[ c2*c1 - s0*s1*s2,  c0*s2,  c1*s2*s0 + c2*s1 ]
[-s0*s1*c2 - c1*s2,  c2*c0,  c2*c1*s0 - s2*s1 ]
[-c0*s1,             -s0,     c0*c1            ]
```

Keep the original signed Q1.15 coefficients for exact comparisons.
Intermediate products are truncated and the two games' lookup tables
differ slightly. F-29 subtracts the camera position at $8e04 from each
object's 16.16 position at +14, takes signed high words, then multiplies
by the camera matrix. $8b26 copies that matrix for static meshes. $8be0
combines it with the object's matrix at +58. $8d22 and $8dc4 flatten
shadows. RoboCop patches constants into its multiply instructions
($7ac26 onwards). Read the current matrix and centre at draw time.

For a signed local vertex v, compute P = translation + matrix × v in
wrapping 32-bit integers, **without** normalising the products. For
positive visible depth the projection is

```
z  = P.z >> 16
sx = centre.x + trunc_towards_zero((P.x >> 8) / z)
sy = centre.y + trunc_towards_zero((P.y >> 8) / z)
```

Shifts are arithmetic. The apparent focal length is 256 pixels and Y
increases downwards. Read max X/Y and centre X/Y at $9eb6 or $79058.
The F-29 cockpit sample uses (319,109,160,55), outside centre (160,100).
RoboCop corridor uses (319,149,160,75), driving (319,121,160,60),
flying (319,149,160,75) and duel (319,199,160,169).

**Clipping and culling.** F-29 $8cc0 writes screen X,Y,Z words starting
at $8e46. $8d74 writes camera longs at $8e4c and doubles references.
$9d0a clips polygon edges against z = 16 (raw $100000) before projection.
RoboCop $7a866 or $7a78a writes records at $7d956, each with XYZ longs,
a negative flag for z < 16, and two projected words. All behind returns
−1, mixed returns 1, otherwise 0. Mixed polygons pass through $7c898.
Both fast polygon paths reject wholly offscreen bounds, keep nonnegative
screen cross products of the first three vertices and clip partial polygons
to the viewport. Positive winding is clockwise in these Y-down coordinates.

**Scan conversion.** The CPU walks both edges from the top vertex with
fixed-point X accumulators. F-29 builds a list at $9640 starting with 4×Y,
followed by pairs of inclusive X endpoints, ending with negative left X.
$abd2 selects a relative routine from $abdc. $ac76 clears four planes,
addressed via the row pointers at ($c4), 8,000 bytes apart. Other styles
set or clear individual planes, or use alternating masks such as $c31c.
This matters even with five displayed planes. RoboCop uses a reciprocal
table at $7d7c6 and an 806-byte stack area starting with 2×Y. The end
pair is (319,0). $9e72 holds absolute fill addresses. $9f64 reads the
row offset from $ff30 and adds the screen base at ($c0). Both games
have dedicated line routines and paths that bypass the polygon filler.

## OpenGL work plan

1. Attach a read-only `amiga::Observer` to the transform and dispatch
   addresses. Copy each batch immediately. Record the active program,
   object, display buffer, viewport, palette and draw order. Retain the
   guest simulation, self-modifying code, culling and command branches.
2. First replay polygon spans in an indexed 320×200 target. Compare
   coverage with `fill` records and guest planes before HUD updates.
   Preserve screen-space dithering and plane masks. Use the existing
   line palette and buffer-flip timing. Keep depth testing off for parity.
3. Replace edge walking with projected geometry, checking the same trace.
   Clip near crossings before division. Preserve the observed winding,
   handle degenerate faces and check edge inclusion against the span
   reference. Then raise the viewport resolution. A depth buffer would
   change overlapping and coplanar details and needs separate evaluation.
4. Keep sky, cockpit, HUD, sprites and guest reads of the framebuffer
   working during the transition. Verify compositing and back-buffer
   ownership before suppressing any guest rasterisation.

### Evidence and limits

The model reader parsed 104 F-29 resources (465 model records, 1,627
placements) and 41 RoboCop disk entries (804 model records, 1,272 RW
placements, counting repeated files on different disks). These counts
include distance variants within models only once per model header.
Room layouts, animations, scripts and every extension's purpose have
not been decoded.

For SKR the four F5 states above produced 4,973 checked vertices in
183 batches and 924 polygon fills. For FLT, mission 1 on.state plus
states saved at frame 2500 of missions 2–5 using their smoke scripts
produced 4,835 vertices in 373 batches and 1,839 fills. All completed
transform buffers matched. The comparison starts with the guest's
matrix and translation. It checks projection when the guest writes
projected words and camera coordinates on the F-29 near path. It
does not independently verify clipping, visibility or pixel colours.
