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
  int cockpit = 0;   // with these, on a monitor: 0 = original picture, 1 = 3D cockpit
  int filter = 0;    // picture: 0 = sharp pixels, 1 = smoothed

  // Calls f(key, value, least, most) for each.
  template <class F> void each(F f) {
    f("cpu_speed", cpu_speed, 1, 16);
    f("native", native, 0, 1);
    f("smooth", smooth, 0, 1);
    f("distance", distance, 1, 8);
    f("cockpit", cockpit, 0, 1);
    f("filter", filter, 0, 1);
  }

  void load(const std::filesystem::path& path) {
    std::ifstream in(path);
    for (std::string line; std::getline(in, line);) {
      if (!line.empty() && line.back() == '\r') line.pop_back();
      const size_t eq = line.find('=');
      if (eq == std::string::npos) continue;
      each([&](const char* key, int& value, int least, int most) {
        if (line.compare(0, eq, key) == 0) value = std::clamp(std::atoi(line.c_str() + eq + 1), least, most);
      });
    }
  }
  bool save(const std::filesystem::path& path) {
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    std::ofstream out(path);
    each([&](const char* key, int& value, int, int) { out << key << "=" << value << "\n"; });
    return bool(out.flush());
  }
};

// $XDG_<name>_HOME/f29-retaliator, or below the home directory; empty if unknown.
// On Windows the two XDG names map to %APPDATA% and %LOCALAPPDATA%.
inline std::filesystem::path user_dir(const char* variable, const char* fallback) {
  if (const char* xdg = std::getenv(variable); xdg && *xdg)
    return std::filesystem::path(xdg) / "f29-retaliator";
#ifdef _WIN32
  (void)fallback;
  const bool config = std::string(variable) == "XDG_CONFIG_HOME";
  const char* win = std::getenv(config ? "APPDATA" : "LOCALAPPDATA");
  if (!win || !*win) win = std::getenv("APPDATA");
  if (!win || !*win) win = std::getenv("USERPROFILE");
  if (win && *win) return std::filesystem::path(win) / "f29-retaliator";
#else
  if (const char* home = std::getenv("HOME"); home && *home)
    return std::filesystem::path(home) / fallback / "f29-retaliator";
#endif
  return {};
}
