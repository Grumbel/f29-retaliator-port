# f29rx

Goal: port the game F-29 Retaliator (Amiga and DOS) to Linux, first by running the original
code on emulated chips, later with native enhancements. Whatever both versions can share is shared. The emulator and frontend come
from the RoboCop 3 port, which has the same 3D engine.

- `src/m68k/` – 68000 interpreter. `build/cpu_sst <suite>/v1/*.json.bin` runs
  the SingleStepTests 68000 suite (https://github.com/SingleStepTests/m68000).
- `src/computer.hpp` – what the frontend knows of either machine; `src/media.*` finds the games.
- `src/x86/` – 80286 interpreter; `build/x86_sst` runs the SingleStepTests 80286 suite.
- `src/pc/` – the PC: `machine.*` (scheduler, ports, savestates: increase its `VERSION`),
  `services.*` (BIOS and DOS, answered by the host), `vga.*`, `pit.*`, `opl.*`;
  `effects.*` and `synth.cpp` play new sound effects instead of the speaker's; `jet.hpp` is the engine.
- `src/amiga/machine.*` – scheduler (one scanline at a time), interrupts, bus,
  registers, keyboard, disk DMA, boot stub; `display.cpp`, `blitter.cpp`,
  `paula.cpp`, `cia.*`, `floppy.*` – the chips.
- `src/amiga/savestate.cpp` – savestates. New machine state must be added there
  (and `VERSION` increased). `src/slots.hpp` is the file format.
- `src/frontend.*` – SDL3 window, sound, menu, scripted input; `src/input.hpp`,
  `src/disk_store.hpp` (which disk is used, its saved copy), `src/settings.hpp`.
- `src/startup_report.hpp` – version, game and paths, printed at the start.
- `src/ui.hpp` – canvas and colours of the port's menu (`src/menu.hpp`) and help
  (`src/pilot_card.hpp`), drawn at the display's resolution with `src/stroke_font.hpp`.
- `src/error_window.*`, `src/error_page.hpp` – window that says why the port cannot start.
- `src/vr*.hpp`, `src/vr.cpp` – OpenXR and the 3D cockpit, also used on a monitor;
  `docs/vr.md`, `tests/check_vr.sh DISK`.
- `src/step_clock.hpp` – when the steps of the game are shown, for smooth motion.
- `src/motion.hpp` – g-forces and shaking in the 3D cockpit.
- `src/did/` – native drawing of the 3D scenes: `scene.hpp` reads them from the
  guest, `exact.*` is pixel-exact and the reference;
  `frame.*` (recorded scenes, interpolation, view distance) and `painter.*` draw at
  any resolution, `smooth.*` with the CPU, `src/gl_view.*` with OpenGL.
  `specks.hpp` adds dots on the ground, which the original does not have.
  `build/did_render` compares with the original and writes pictures; run it with
  `--fuzz` after changes. `docs/rendering.md` explains the 3D engine.
- `src/native_view.*` – puts these scenes into the picture of the game; `native_amiga.cpp` and
  `native_pc.cpp` find them. The latter translates to the Amiga's memory layout, which `src/did/` reads; `view` in a
  script writes it.
- `website/`, `nix/site.nix` – the page at https://f29rx.github.io/. CI
  (`.github/workflows/`) publishes Windows, R36S and WebAssembly separately on the
  `continuous` release; `f29rx/f29rx.github.io` only deploys.
- `docs/game.md` – what is known about the disk and the game code.

Rules:
- Never commit disk images or extracted game data.
- Test with `ctest --test-dir build`, `tests/smoke.sh DISK [OUTDIR]` and
  `tests/smoke_dos.sh DIRECTORY [OUTDIR]`; look
  at the screenshots. `tests/run.sh` runs one script. Headless runs are
  deterministic and faster than real time; use savestates to skip the intro.
