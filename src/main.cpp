// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// f29rx: command line.
// Before every include: SDL otherwise renames main() to SDL_main, which on
// Windows makes its startup call WinMain.
#define SDL_MAIN_HANDLED
#include "error_window.hpp"
#include "game_data.h"
#include "frontend.hpp"
#include "startup_report.hpp"

#include <SDL3/SDL_main.h>

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>

#ifndef F29_VERSION
#define F29_VERSION "dev"
#endif

namespace {

void usage(FILE* out) {
  fprintf(out,
          "Usage: f29rx [options] [GAME]\n"
          "\n"
          "GAME is the original game. Amiga version: an ADF image of the disk. DOS version:\n"
          "the directory with RETAL.00, RETAL.01 and the program. A ZIP file with one of\n"
          "them inside, or a directory where one can be found, will do as well; this is the\n"
          "current directory if there is no GAME. If both are there, the Amiga version is\n"
          "used.\n"
          "\n"
          "  --amiga, --dos       use this version\n"
          "  --ntsc               60 Hz NTSC Amiga (default: 50 Hz PAL)\n"
          "  --cpu-speed N        N times the speed of the usual CPU (1-16); also makes the\n"
          "                       game run faster (default: 1, or as set in the menu)\n"
          "  --disk-speed N       N times the speed of the disk drive (1-100, default 1)\n"
          "  --scale N            window size, about N x 341x200 (default 3)\n"
          "  -g, --geometry WxH   window size in pixels\n"
          "  -f, --fullscreen     start in full screen (toggle: Alt+Return, Amiga also F11)\n"
          "  --original           start with the original 3D scenes (Alt+G switches)\n"
          "  --vr                 head-mounted display via OpenXR (or F29_VR_SIM)\n"
          "  --vr-cockpit MODE    VR cockpit: 3d (default) or hybrid\n"
          "  --vr-mono            VR without stereo eye separation\n"
          "  --com N              DOS Head to Head COM port (1-4; default 3 with TCP)\n"
          "  --com-listen [H:]P   listen for a TCP null-modem peer on port P\n"
          "  --com-connect H:P    connect to a TCP null-modem peer at H:P\n"
          "  --config-dir DIR     where settings are kept (default: $XDG_CONFIG_HOME/f29rx)\n"
          "  --state-dir DIR      where the pilots' log and savestates are kept\n"
          "                       (default: $XDG_STATE_HOME/f29rx)\n"
          "  --user-data-dir DIR  where your own sounds are (default: $XDG_DATA_HOME/f29rx)\n"
          "  --show-paths         print these directories and exit\n"
          "  --no-save            do not keep the pilots' log\n"
          "  -h, --help           print this and exit\n"
          "  -v, --version        print the version and exit\n"
          "\n"
          "Testing:\n"
          "  --headless           no window and no sound, as fast as possible\n"
          "  --fast               do not wait for real-time pacing\n"
          "  --script FILE        play back scripted input (see src/script.hpp)\n"
          "  --frames N           quit after N frames\n"
          "  --wav FILE           record the sound\n"
          "  --verbose            log disk accesses and display modes\n");
}

bool parse_args(int argc, char** argv, Options& opt) {
  for (int i = 1; i < argc; ++i) {
    std::string a = argv[i];
    auto value = [&]() -> std::string {
      if (i + 1 < argc) return argv[++i];
      fprintf(stderr, "f29rx: %s needs a value\n", a.c_str());
      std::exit(2);
    };
    auto number = [&]() {
      std::string v = value();
      char* end = nullptr;
      long n = std::strtol(v.c_str(), &end, 10);
      if (v.empty() || *end || n < 1 || n > 1000000000) {
        fprintf(stderr, "f29rx: bad number for %s: %s\n", a.c_str(), v.c_str());
        std::exit(2);
      }
      return int(n);
    };
    if (a == "-h" || a == "--help") { usage(stdout); std::exit(0); }
    else if (a == "-v" || a == "--version") { puts("f29rx " F29_VERSION); std::exit(0); }
    else if (a == "--amiga") opt.which = DiskStore::Which::Amiga;
    else if (a == "--dos") opt.which = DiskStore::Which::Pc;
    else if (a == "--ntsc") opt.machine.video = amiga::Video::NTSC;
    else if (a == "--cpu-speed") opt.cpu_speed = std::min(number(), Computer::MAX_CPU_SPEED);
    else if (a == "--disk-speed") opt.machine.disk_speed = number();
    else if (a == "--scale") opt.scale = std::min(number(), 16);
    else if (a == "-g" || a == "--geometry") {
      const std::string v = value();
      if (std::sscanf(v.c_str(), "%dx%d", &opt.width, &opt.height) != 2 || std::min(opt.width, opt.height) < 16 ||
          std::max(opt.width, opt.height) > 8192) { fprintf(stderr, "f29rx: bad size: %s\n", v.c_str()); return false; }
    }
    else if (a == "-f" || a == "--fullscreen") opt.fullscreen = true;
    else if (a == "--original") opt.original = true;
    else if (a == "--vr") opt.vr = true;
    else if (a == "--vr-cockpit") {
      const std::string v = value();
      if (v == "3d") opt.vr_3d_cockpit = true;
      else if (v == "hybrid") opt.vr_3d_cockpit = false;
      else { fprintf(stderr, "f29rx: --vr-cockpit expects 3d or hybrid, got %s\n", v.c_str()); return false; }
    }
    else if (a == "--vr-mono") opt.vr_mono = true;
    else if (a == "--com") {
      const int port = number();
      if (port < 1 || port > 4) { fprintf(stderr, "f29rx: --com expects 1-4, got %d\n", port); return false; }
      opt.pc.com_port = port;
    }
    else if (a == "--com-listen") opt.com_listen = value();
    else if (a == "--com-connect") opt.com_connect = value();
    else if (a == "--config-dir" || a == "--state-dir" || a == "--user-data-dir") {
      const std::string dir = value();
      user_dirs_option(a.c_str(), dir.c_str());
    } else if (a == "--show-paths") opt.show_paths = true;
    else if (a == "--no-save") opt.save = false;
    else if (a == "--headless") opt.headless = true;
    else if (a == "--fast") opt.fast = true;
    else if (a == "--script") opt.script = value();
    else if (a == "--frames") opt.frames = number();
    else if (a == "--wav") opt.wav = value();
    else if (a == "--verbose") opt.machine.verbose = opt.pc.verbose = true;
    else if (a.size() > 1 && a[0] == '-') { fprintf(stderr, "f29rx: unknown option %s\n", a.c_str()); return false; }
    else opt.disks.push_back(a);
  }
  opt.game_given = !opt.disks.empty();
  if (!opt.game_given) opt.disks.push_back(".");
  return true;
}

// Also in a window, unless this is a test run, or on the web page.
int fail(const Options& opt, const std::string& message) {
  fprintf(stderr, "f29rx: %s\n", message.c_str());
#ifdef __EMSCRIPTEN__
  (void)opt;
  EM_ASM({ Module.cannotStart(UTF8ToString($0)); }, message.c_str());
#else
  if (!opt.headless && opt.script.empty() && opt.frames < 0)
    show_error_window(message, opt.width ? opt.width : Frontend::VIEW_W * opt.scale / 3,
                      opt.height ? opt.height : Frontend::VIEW_H * opt.scale / 3, opt.fullscreen);
#endif
  return 1;
}

#if !defined(F29_GLES)
// Asks for the game in a window, or takes the one that was chosen there before.
std::string find_game(const Options& opt) {
  GameData wanted{};
  wanted.title = "f29rx";
  wanted.expected = "Choose F-29 Retaliator: an ADF image of the Amiga version, RETAL.00 in the directory of "
                    "the DOS version, or a ZIP file with one of them.";
  wanted.hint = "Of the Amiga versions, [cr SKR] is known to work.";
  wanted.variable = "F29RX_DATA";
  wanted.settings = user_dir(USER_CONFIG);
  wanted.key = "game";
  wanted.filter_name = "Games";
  wanted.filter = "adf;zip;00;ADF;ZIP";
  wanted.fullscreen = opt.fullscreen;
  wanted.valid = [](const char* path, void* which) {
    DiskStore store;
    media::Game game;
    std::string error;
    return store.open({path}, *static_cast<const DiskStore::Which*>(which), false, game, error);
  };
  DiskStore::Which which = opt.which;
  wanted.user = &which;
  SDL_SetAppMetadata("f29rx", F29_VERSION, "f29rx");
  char* const found = game_data_find(&wanted, nullptr, true);
  const std::string path = found ? found : "";
  SDL_free(found);
  return path;
}
#endif

}  // namespace

int main(int argc, char** argv) {
  user_dirs_init("f29rx");
  Options opt;
  if (!parse_args(argc, argv, opt)) {
    usage(stderr);
    return 2;
  }
  if (opt.show_paths) {
    user_dirs_show(stdout);
    return 0;
  }
  startup_report::print_program(opt, F29_VERSION);
  DiskStore store;
  media::Game game;
  std::string error;
  bool opened = store.open(opt.disks, opt.which, opt.save, game, error);
#if !defined(F29_GLES)  // The web page and handhelds have no dialogs, and say where to put the game.
  if (!opened && !opt.game_given && !opt.headless && opt.script.empty() && opt.frames < 0) {
    const std::string path = find_game(opt);
    if (path.empty()) return 1;
    opt.disks = {path};
    opened = store.open(opt.disks, opt.which, opt.save, game, error);
  }
#endif
  if (!opened) return fail(opt, error);
  startup_report::print_game(opt, game, store);
  if (!opt.com_listen.empty() && !opt.com_connect.empty())
    return fail(opt, "use only one of --com-listen and --com-connect");
  if ((!opt.com_listen.empty() || !opt.com_connect.empty()) && !opt.pc.com_port)
    opt.pc.com_port = 3;  // COM3 avoids the game's boot-time serial mouse probe on COM1/COM2
  std::unique_ptr<Computer> machine;
  if (game.platform == Platform::Pc) {
    auto computer = std::make_unique<pc::Machine>(opt.pc);
    if (!computer->boot(std::move(game.files), game.program))
      return fail(opt, game.name + " is not a DOS program.\n\n" + DiskStore::HINT);
    std::string net_error;
    std::unique_ptr<pc::SerialLink> link;
    if (!opt.com_listen.empty()) link = pc::TcpSerialLink::listen(opt.com_listen, net_error);
    else if (!opt.com_connect.empty()) link = pc::TcpSerialLink::connect(opt.com_connect, net_error);
    if (!net_error.empty()) return fail(opt, "COM port network error: " + net_error);
    if (link) computer->set_serial_link(std::move(link));
    machine = std::move(computer);
  } else {
    if (!opt.com_listen.empty() || !opt.com_connect.empty())
      return fail(opt, "--com-listen/--com-connect are only supported for the DOS version");
    auto computer = std::make_unique<amiga::Machine>(opt.machine);
    if (!computer->boot({std::move(game.disk)}))
      return fail(opt, std::string("This is not a bootable Amiga disk.\n\n") + DiskStore::HINT);
    machine = std::move(computer);
  }
  Frontend frontend(opt, *machine, store);
  if (!frontend.init()) return 1;
  return frontend.run();
}
