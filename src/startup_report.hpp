// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// What f29rx says on stdout when it starts: its version, the game it has found,
// and where everything is read from and written to.
#pragma once

#include "frontend.hpp"

#include <SDL3/SDL.h>

#include <cstdio>
#include <filesystem>
#include <string>
#include <system_error>

namespace startup_report {

inline void line(const char* name, const std::string& value) { printf("  %-12s %s\n", name, value.c_str()); }

inline std::string full_path(const std::filesystem::path& path) {
  std::error_code ec;
  std::filesystem::path full = std::filesystem::absolute(path, ec).lexically_normal();
  if (ec) return path.string();
  if (!full.has_filename() && full.has_relative_path()) full = full.parent_path();  // "dir/." becomes "dir/"
  return full.string();
}

inline std::string place(const std::filesystem::path& path, const char* missing) {
  std::error_code ec;
  return full_path(path) + (std::filesystem::exists(path, ec) ? "" : std::string(" (") + missing + ")");
}

// Before the game is looked for, so that it is there as well if that fails.
inline void print_program(const Options& opt, const char* version) {
  const std::filesystem::path state = DiskStore::state_dir(opt.save_dir);  // may say that it moves files
  const int sdl = SDL_GetVersion();
  printf("f29rx %s\n", version);
  line("System:", std::string(SDL_GetPlatform()) + ", SDL " + std::to_string(SDL_VERSIONNUM_MAJOR(sdl)) + "." +
                      std::to_string(SDL_VERSIONNUM_MINOR(sdl)) + "." + std::to_string(SDL_VERSIONNUM_MICRO(sdl)));
#ifdef F29_GLES
  const std::string gl = "OpenGL ES 3.0";
#else
  const std::string gl = "OpenGL 3.3";
#endif
#ifdef F29_OPENXR
  line("Built with:", gl + ", OpenXR");
#else
  line("Built with:", gl + ", no OpenXR");
#endif
  for (const std::string& path : opt.disks) line("Game from:", full_path(path));
  if (opt.headless) {
    line("Settings:", "defaults (--headless)");
  } else {
    const std::filesystem::path settings = settings_file();
    line("Settings:", settings.empty() ? "not kept, there is no home directory" : place(settings, "not there yet, using defaults"));
  }
  line("Saves:", state.empty() ? "not kept, there is no home directory" : place(state, "not there yet"));
  fflush(stdout);
}

inline void print_game(const Options& opt, const media::Game& game, const DiskStore& store) {
  const bool dos = game.platform == Platform::Pc;
  char checksum[16];
  snprintf(checksum, sizeof checksum, "%08x", store.checksum());
  line("Game:", full_path(game.name));
  line("Version:", std::string(dos ? "DOS" : opt.machine.video == amiga::Video::NTSC ? "Amiga, 60 Hz NTSC" : "Amiga, 50 Hz PAL") +
                       ", checksum " + checksum);
  const std::filesystem::path log = store.log_path();
  line("Pilots' log:", !opt.save     ? "not kept (--no-save)"
                       : log.empty() ? "not kept, there is no home directory"
                                     : place(log, "not there yet, using the original"));
  if (const std::filesystem::path states = store.states_dir(); !states.empty()) {
    const size_t count = store.state_files().size();
    line("Savestates:", full_path(states) + " (" + (count ? std::to_string(count) : "none") + ")");
  } else {
    line("Savestates:", "not kept, there is no home directory");
  }
  if (const std::filesystem::path sounds = store.sounds_dir(); dos && !sounds.empty())
    line("Own sounds:", place(sounds, "optional, not there"));
  if (!opt.script.empty()) line("Script:", full_path(opt.script));
  if (!opt.wav.empty()) line("Recording:", full_path(opt.wav));
  fflush(stdout);
}

}  // namespace startup_report
