// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// Scripted input for automated runs, one event per line:
//   <frame> <command> [args]      "+N" counts from the previous event
//   key <SDL scancode name, "_" for space> [down|up|tap]
//   joy <subset of udlrfg, or ->   mouse <dx> <dy>   lmb|rmb <0|1>
//   shot <file.ppm>   ram <file>   quit
//   view <file.ppm> (what an OpenGL window shows; else only native scenes, after "set native 1")
//   save <file>   load <file> (savestates)
//   button <SDL gamepad button name> [down|up] (kept until changed)
//   axes <x> <y> <left trigger> <right trigger> (up to 32767; kept)
//   axes <lx> <ly> <rx> <ry> <left trigger> <right trigger>
//   menu toggle|<key name> (the port's menu; headless, the game goes on)
//   set <setting> <number> (as in the settings file)
//   look <right> <up> (degrees; the head in the 3D cockpit on a monitor)
//   profile <file> (first use starts it, the second writes it)
#pragma once

#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

struct ScriptEvent {
  uint64_t frame;
  std::string cmd;
  std::vector<std::string> args;
};

inline bool load_script(const std::string& path, std::vector<ScriptEvent>& events) {
  std::ifstream in(path);
  if (!in) return false;
  std::string line;
  uint64_t last = 0;
  while (std::getline(in, line)) {
    std::istringstream ss(line);
    std::string at, arg;
    if (!(ss >> at) || at[0] == '#') continue;
    ScriptEvent e;
    ss >> e.cmd;
    e.frame = at[0] == '+' ? last + std::strtoull(at.c_str() + 1, nullptr, 10)
                           : std::strtoull(at.c_str(), nullptr, 10);
    last = e.frame;
    while (ss >> arg) e.args.push_back(arg);
    events.push_back(e);
  }
  return true;
}
