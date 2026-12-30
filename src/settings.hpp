// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// What the menu can change, and the file it is kept in ("key=value" lines).
#pragma once

#include "user_dirs.h"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

struct Settings {
  int cpu_speed = 1;
  int native = 1;    // 3D scenes: 0 = original, 1 = drawn at the resolution of the window
  int smooth = 1;    // these move between the steps of the game
  int distance = 4;  // how far one can see in them, multiple of the original
  int specks = 1;    // on the ground in them, to see how fast one flies
  int haze = 1;      // aerial perspective in them: distant objects take on the sky's colour
  int cockpit = 1;   // with these, on a monitor: 0 = original picture, 1 = 3D cockpit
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
    f("haze", haze, 0, 1);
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

// One of the user's directories; empty if there is none.
inline std::filesystem::path user_path(UserDir kind) {
  const char* dir = user_dir(kind);
  return dir ? std::filesystem::path(reinterpret_cast<const char8_t*>(dir)) : std::filesystem::path();
}

// Empty if there is no place for it.
inline std::filesystem::path settings_file() {
  const std::filesystem::path dir = user_path(USER_CONFIG);
  return dir.empty() ? dir : dir / "settings.conf";
}
