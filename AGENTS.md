# F-29 Retaliator port

Goal: port the Amiga game to Linux, first by running the original code on
emulated chips, later with native enhancements. The emulator and frontend come
from the RoboCop 3 port, which has the same 3D engine.

- `src/m68k/` – 68000 interpreter. `build/cpu_sst <suite>/v1/*.json.bin` runs
  the SingleStepTests 68000 suite (https://github.com/SingleStepTests/m68000).
- `src/amiga/machine.*` – scheduler (one scanline at a time), interrupts, bus,
  registers, keyboard, disk DMA, boot stub; `display.cpp`, `blitter.cpp`,
  `paula.cpp`, `cia.*`, `floppy.*` – the chips; `disk_image.*` finds ADFs.
- `src/amiga/savestate.cpp` – savestates. New machine state must be added there
  (and `VERSION` increased). `src/slots.hpp` is the file format.
- `src/frontend.*` – SDL3 window, sound, menu, scripted input; `src/input.hpp`,
  `src/disk_store.hpp` (which disk is used, its saved copy), `src/settings.hpp`.
- `docs/game.md` – what is known about the disk and the game code.

Rules:
- Never commit disk images or extracted game data.
- Test with `ctest --test-dir build` and `tests/smoke.sh DISK [OUTDIR]`; look
  at the screenshots. `tests/run.sh` runs one script. Headless runs are
  deterministic and faster than real time; use savestates to skip the intro.
