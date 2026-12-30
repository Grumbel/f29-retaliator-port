// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// The new sound effects of the DOS version: all can be heard, they end or go round
// without a click, and they follow the state of the game's sound driver.
// Usage: effects_test [DIRECTORY]     (writes them there, as templates for others)
#include "files.hpp"
#include "pc/effects.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace {

constexpr int RATE = 48000;
constexpr uint16_t PROGRAM = 0x810;
constexpr uint32_t DRIVER = 0x5C620;
int failures = 0;

void check(bool ok, const std::string& what) {
  if (ok) return;
  std::fprintf(stderr, "effects_test: %s\n", what.c_str());
  ++failures;
}

double loudness(const std::vector<int16_t>& audio) {
  double sum = 0;
  for (int16_t v : audio) sum += double(v) * v;
  return std::sqrt(sum / double(audio.size()));
}

void check_sound(int effect, const char* directory) {
  const std::string name = pc::Effects::name(effect);
  const std::vector<float> s = pc::Effects::synthesize(effect, RATE);
  if (s.empty()) { check(false, name + " is missing"); return; }
  float most = 0, step = 0;
  bool finite = true;
  for (size_t i = 0; i < s.size(); ++i) {
    finite = finite && std::isfinite(s[i]);
    most = std::max(most, std::abs(s[i]));
    if (i) step = std::max(step, std::abs(s[i] - s[i - 1]));
  }
  check(finite && most > .1f && most <= 1.001f, name + " has a peak of " + std::to_string(most));
  if (pc::Effects::loops(effect)) check(std::abs(s.front() - s.back()) <= 1.5f * step, name + " clicks when it starts again");
  else check(std::abs(s.back()) < .01f, name + " ends with a click");
  if (!directory) return;
  std::vector<int16_t> stereo;
  for (float v : s) stereo.insert(stereo.end(), 2, int16_t(v * 32000));
  WavWriter out;
  check(out.open(std::string(directory) + "/" + name + ".wav", RATE), "cannot write " + name);
  out.add(stereo.data(), s.size());
}

class Driver {
public:
  Driver() {
    constexpr uint8_t CODE[] = {0x8A, 0xDA, 0xD0, 0xE3, 0x8B, 0xBF, 0x5C, 0x0E, 0x8B, 0x15};
    std::copy(std::begin(CODE), std::end(CODE), ram.begin() + pc::Effects::routine(PROGRAM));
    ram[DRIVER + 0xE62] = 0xFF;
    effects.set_on(true);
  }
  void channel(int n, int effect, uint8_t step = 0) {
    uint8_t* c = &ram[DRIVER + (n ? 0xE43 : 0xE2A)];
    c[2] = uint8_t(effect);
    c[0xD] = step;
  }
  void game(uint32_t at, uint16_t value) {
    ram[(PROGRAM << 4) + at] = uint8_t(value);
    ram[(PROGRAM << 4) + at + 1] = uint8_t(value >> 8);
  }
  // How much the loudness differs between fifths of a second, next to its mean.
  double unsteady() const {
    std::vector<double> parts;
    constexpr size_t PART = 2 * RATE / 5;
    for (size_t at = 0; at + PART <= last.size(); at += PART) parts.push_back(loudness({last.begin() + long(at), last.begin() + long(at + PART)}));
    double mean = 0, square = 0;
    for (double p : parts) mean += p / double(parts.size());
    for (double p : parts) square += (p - mean) * (p - mean) / double(parts.size());
    return std::sqrt(square) / mean;
  }
  // The part of the sound that is bright.
  double bright() const {
    std::vector<int16_t> steps;
    for (size_t i = 2; i < last.size(); ++i) steps.push_back(int16_t((last[i] - last[i - 2]) / 2));
    return loudness(steps) / loudness(last);
  }
  // Loudness of the last half of these seconds.
  double play(double seconds) {
    std::vector<int16_t> all;
    for (int i = 0; i < int(seconds * 70); ++i) {
      std::vector<int16_t> audio(2 * 685);
      if (flying) ++ram[(PROGRAM << 4) + 0x3988];
      effects.mix(ram.data(), PROGRAM, audio, 685);
      all.insert(all.end(), audio.begin(), audio.end());
    }
    all.erase(all.begin(), all.begin() + long(all.size() / 4 * 2));
    last = all;
    return loudness(all);
  }
  std::vector<uint8_t> ram = std::vector<uint8_t>(1 << 20);
  std::vector<int16_t> last;
  bool flying = false;
  pc::Effects effects{RATE};
};

}  // namespace

int main(int argc, char** argv) {
  for (int i = 1; i < pc::Effects::COUNT; ++i) check_sound(i, argc > 1 ? argv[1] : nullptr);

  Driver d;
  check(pc::Effects::found(d.ram.data(), PROGRAM), "the driver is not found");
  check(!pc::Effects::found(d.ram.data(), PROGRAM + 1), "a driver is found where there is none");
  check(d.play(1) == 0, "there is sound without an effect");

  constexpr uint32_t THROTTLE = 0xB43A, SPEED = 0xAE68, LOAD = 0xAB64, HEIGHT = 0x5115, FLAGS = 0xFB3A, VIEW = 0xA720;
  d.game(LOAD, 10);
  d.game(HEIGHT, 2520);  // 10000 feet
  d.flying = true;
  d.channel(0, pc::Effects::ENGINE_INSIDE);
  const double idle = d.play(4);
  d.game(THROTTLE, 500);
  const double full = d.play(4);
  check(idle > 100 && full > 1.3 * idle, "the engine does not follow the throttle");
  d.play(20);
  check(d.unsteady() < .05, "the engine goes up and down by " + std::to_string(d.unsteady()));
  const double inside = d.bright(), muffled = loudness(d.last);
  d.game(VIEW, 4);
  d.channel(0, pc::Effects::ENGINE_OUTSIDE);
  const double blast = d.play(4);
  check(d.bright() > 3 * inside, "the cockpit does not muffle the engine");
  check(blast > 1.5 * muffled, "the engine is not louder from outside");
  d.effects.set_volumes({.engine = .2f});
  check(d.play(2) < .5 * blast, "the volume of the engine does not change");
  d.effects.set_volumes({.engine = 0});
  check(d.play(2) == 0, "the engine cannot be switched off");
  d.effects.set_volumes({});
  d.game(VIEW, 0);
  d.channel(0, pc::Effects::ENGINE_INSIDE);
  d.game(SPEED, 6400);
  const double fast = d.play(4);
  check(fast > 1.1 * full, "the air does not follow the speed");
  d.game(LOAD, 40);
  check(d.play(4) > 1.05 * fast, "a hard turn is not heard");
  d.game(LOAD, 10);
  d.game(SPEED, 4000);  // at full speed the wind is as loud
  const double dry = d.play(4);
  d.game(FLAGS, 2);
  check(d.play(4) > 1.2 * dry, "the afterburner is not heard");
  d.game(FLAGS, 0);
  d.play(2);
  d.channel(0, 13);  // an explosion on the engine's channel
  d.channel(0, 0);
  check(d.play(.1) > .5 * full, "the engine stops for an explosion");
  d.ram[DRIVER + 0xE62] = 0;
  check(d.play(.5) == 0, "there is sound though the game has switched it off");
  d.ram[DRIVER + 0xE62] = 0xFF;
  check(d.play(4) > .3 * full, "the wind stops with the engine");
  d.flying = false;
  check(d.play(4) == 0, "the engine does not stop, or the wind of a plane that stands");

  d.flying = true;  // without an engine
  d.game(SPEED, 1600);
  const double slow_wind = d.play(4);
  const double murmur = d.bright();
  d.game(SPEED, 5600);
  check(slow_wind > 10 && d.play(4) > 5 * slow_wind, "the wind does not follow the speed");
  check(d.bright() > 1.5 * murmur, "the wind does not get brighter with speed");
  check(d.unsteady() < .05, "the wind goes up and down by " + std::to_string(d.unsteady()));
  d.game(SPEED, 2000);
  const double middle = d.play(4);
  d.game(HEIGHT, 10020);  // 40000 feet
  check(d.play(8) < .5 * middle, "the wind is not quieter far up");
  d.game(HEIGHT, 25);
  check(d.play(8) > 1.5 * middle, "the wind is not louder near the ground");
  d.game(HEIGHT, 2520);
  constexpr uint32_t BRAKES_FLAPS = 0xFF7D + 1, GEAR = 0xFF7F;
  const double clean = d.play(8);
  d.game(GEAR, 2);
  const double gear = d.play(8);
  check(gear > 1.1 * clean, "the gear is not heard");
  d.game(BRAKES_FLAPS, 0x202);  // flaps and gear
  const double flaps = d.play(8);
  check(flaps > 1.05 * gear, "the flaps are not heard");
  d.game(BRAKES_FLAPS - 1, 0x202);  // brakes and flaps
  check(d.play(8) > 1.05 * flaps, "the brakes are not heard");
  d.game(BRAKES_FLAPS - 1, 0);
  d.game(GEAR, 0);
  d.game(SPEED, 0);
  check(d.play(4) < slow_wind, "there is wind without speed");
  d.game(SPEED, 5600);
  d.play(4);
  d.effects.set_volumes({.wind = 0});
  check(d.play(2) == 0, "the wind cannot be switched off");
  d.effects.set_volumes({});
  d.flying = false;
  check(d.play(4) == 0, "the wind does not stop");
  d.game(GEAR, 2);
  check(d.play(1) == 0, "the gear moves without a key");
  d.effects.start(16, 0);
  d.game(GEAR, 0);
  check(d.play(2) > 300, "the gear does not move");
  check(d.play(4) == 0, "the gear moves forever");

  d.effects.start(13, 100);
  check(d.play(1) > 300, "an explosion is not heard");
  check(d.play(6) == 0, "an explosion does not end");
  d.effects.set_volumes({.weapons = 0});
  d.effects.start(13, 100);
  check(d.play(1) == 0, "explosions cannot be switched off");
  d.effects.set_volumes({});
  d.effects.forget();
  d.channel(1, pc::Effects::THREAT, 64);
  check(d.play(1) > 100, "the threat warning is not heard");
  d.channel(1, 0);
  check(d.play(2) == 0, "the threat warning does not stop");
  d.effects.replace(13, std::vector<float>(100, .5f));
  d.effects.start(13, 0);
  check(d.play(.1) == 0, "a replacement is not used");
  d.effects.replace(pc::Effects::ENGINE_INSIDE, std::vector<float>(4800, 0));
  d.channel(0, pc::Effects::ENGINE_INSIDE);
  check(d.play(1) == 0, "the engine goes on though it is replaced");
  return failures != 0;
}
