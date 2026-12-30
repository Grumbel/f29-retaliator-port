// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// What the menu can change, and the file it is kept in ("key=value" lines).
#pragma once

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

struct Settings {
  int cpu_speed = 1;
  int native = 0;    // 3D scenes: 0 = original, 1 = drawn at the resolution of the window
  int smooth = 1;    // these move between the steps of the game
  int distance = 4;  // how far one can see in them, multiple of the original
  int specks = 1;    // on the ground in them, to see how fast one flies
  int cockpit = 0;   // with these, on a monitor: 0 = original picture, 1 = 3D cockpit
  int fov = 90;      // of the 3D cockpit on a monitor: degrees across a 16:9 window
  int motion = 1;    // of the head in it: 0 = none, 1 = normal, 2 = strong
  int vr_motion = 0;  // the same for VR, where it can make sick
  int filter = 0;    // picture: 0 = sharp pixels, 1 = smoothed
  int effects = 1;   // sounds of the DOS version: 0 = on the PC speaker, 1 = new ones
  // In percent. The first is for all, the last for the speaker, the others for the
  // music and the new effects of the DOS version.
  int volume = 100, music_volume = 100, engine_volume = 60, wind_volume = 60, weapon_volume = 100, cockpit_volume = 100, speaker_volume = 100;

  // Calls f(key, value, least, most) for each.
  template <class F> void each(F f) {
    f("cpu_speed", cpu_speed, 1, 16);
    f("native", native, 0, 1);
    f("smooth", smooth, 0, 1);
    f("distance", distance, 1, 8);
    f("specks", specks, 0, 1);
    f("cockpit", cockpit, 0, 1);
    f("fov", fov, 60, 120);
    f("motion", motion, 0, 2);
    f("vr_motion", vr_motion, 0, 2);
    f("filter", filter, 0, 1);
    f("effects", effects, 0, 1);
    f("volume", volume, 0, 100);
    f("music_volume", music_volume, 0, 100);
    f("engine_volume", engine_volume, 0, 100);
    f("wind_volume", wind_volume, 0, 100);
    f("weapon_volume", weapon_volume, 0, 100);
    f("cockpit_volume", cockpit_volume, 0, 100);
    f("speaker_volume", speaker_volume, 0, 100);
  }

  void load(const std::filesystem::path& path) {
    std::ifstream in(path);
    wind_volume = -1;
    for (std::string line; std::getline(in, line);) {
      if (!line.empty() && line.back() == '\r') line.pop_back();
      const size_t eq = line.find('=');
      if (eq == std::string::npos) continue;
      each([&](const char* key, int& value, int least, int most) {
        if (line.compare(0, eq, key) == 0) value = std::clamp(std::atoi(line.c_str() + eq + 1), least, most);
      });
    }
    if (wind_volume < 0) wind_volume = engine_volume;  // they were one before
  }
  bool save(const std::filesystem::path& path) {
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    std::ofstream out(path);
    each([&](const char* key, int& value, int, int) { out << key << "=" << value << "\n"; });
    return bool(out.flush());
  }
};

// The directory for `base`/f29rx. Up to 0.1.0-dev.20 it was called
// f29-retaliator; that one is renamed, or used as it is if that fails.
inline std::filesystem::path app_dir(const std::filesystem::path& base) {
  const std::filesystem::path dir = base / "f29rx", old = base / "f29-retaliator";
  std::error_code ec;
  if (std::filesystem::exists(dir, ec) || !std::filesystem::is_directory(old, ec)) return dir;
  std::filesystem::rename(old, dir, ec);
  return ec ? old : dir;
}

// $XDG_<name>_HOME/f29rx, or below the home directory; empty if unknown.
// On Windows XDG_CONFIG_HOME is %APPDATA%, the others are %LOCALAPPDATA%.
inline std::filesystem::path user_dir(const char* variable, const char* fallback) {
  if (const char* xdg = std::getenv(variable); xdg && *xdg)
    return app_dir(xdg);
#ifdef _WIN32
  (void)fallback;
  const bool config = std::string(variable) == "XDG_CONFIG_HOME";
  const char* win = std::getenv(config ? "APPDATA" : "LOCALAPPDATA");
  if (!win || !*win) win = std::getenv("APPDATA");
  if (!win || !*win) win = std::getenv("USERPROFILE");
  if (win && *win) return app_dir(win);
#else
  if (const char* home = std::getenv("HOME"); home && *home)
    return app_dir(std::filesystem::path(home) / fallback);
#endif
  return {};
}

// Empty if there is no place for it.
inline std::filesystem::path settings_file() {
  const std::filesystem::path dir = user_dir("XDG_CONFIG_HOME", ".config");
  return dir.empty() ? dir : dir / "settings.conf";
}
