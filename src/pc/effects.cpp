// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// Playing the new sound effects; synth.cpp makes them.
#include "pc/effects.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace pc {

namespace {

// Offsets in the segment of the driver. A channel has 25 bytes.
constexpr uint32_t CHANNEL[2] = {0xE2A, 0xE43}, SWITCH = 0xE62;
constexpr uint32_t PLAYING = 2, STEP = 0xD, PITCH = 0x12;  // in a channel
constexpr uint32_t FLAGS = 0xFB3A;                         // in the segment of the program
constexpr double TICKS = 505;                              // of the driver, per second
constexpr size_t MOST_VOICES = 16;

constexpr const char* NAMES[Effects::COUNT] = {
  nullptr, "wind", "engine-outside", "engine-inside", "threat", "autopilot",
  "explosion-1-farthest", "explosion-2", "explosion-3", "explosion-4", "explosion-5", "explosion-6",
  "explosion-7", "explosion-8-nearest", "stall", "switch", "key", "select", "lock", "cannon",
  "chaff-flare", "missile-launch", "opponent-hits-target", "opponent-hits", "hit-target", "hit",
  "touchdown", "eject-alarm", "crash", "nuke", "mission-end", "afterburner"};

// How loud, next to each other. Explosions are already quieter in the distance.
constexpr float LEVEL[Effects::COUNT] = {
  0, .10f, .22f, .16f, .20f, .10f, .60f, .60f, .60f, .60f, .60f, .60f, .60f, .60f, .22f, .16f, .14f, .14f, .20f, .42f,
  .35f, .50f, .22f, .22f, .22f, .22f, .35f, .30f, .75f, .85f, .25f, .24f};

uint16_t word(const uint8_t* p) { return uint16_t(p[0] | p[1] << 8); }

}  // namespace

const char* Effects::name(int effect) { return NAMES[effect]; }

bool Effects::loops(int effect) {
  return effect == WIND || effect == ENGINE_OUTSIDE || effect == ENGINE_INSIDE || effect == EJECT_ALARM || effect == AFTERBURNER;
}

void Effects::set_on(bool on) {
  if (on == on_) return;
  on_ = on;
  forget();
  if (!on) return;
  for (int i = 1; i < COUNT; ++i)
    if (sounds_[size_t(i)].empty()) sounds_[size_t(i)] = synthesize(i, rate_);
}

void Effects::replace(int effect, std::vector<float> samples) {
  if (effect < 1 || effect >= COUNT || samples.empty()) return;
  forget();
  sounds_[size_t(effect)] = std::move(samples);
}

void Effects::forget() {
  voices_.clear();
  for (Loop& l : loops_) l = {l.effect};
  quiet_ = 0;
  next_beep_ = 0;
  volume_ = 0;
}

bool Effects::found(const uint8_t* ram, uint16_t program) {
  constexpr uint8_t CODE[] = {0x8A, 0xDA, 0xD0, 0xE3, 0x8B, 0xBF, 0x5C, 0x0E, 0x8B, 0x15};
  const uint32_t at = routine(program);
  return at + 0x1000 < 1 << 20 && std::memcmp(ram + at, CODE, sizeof CODE) == 0;
}

void Effects::start(int effect, size_t delay) {
  // 0 ends what is on the channel. Here only loops need that, and follow() sees it.
  if (!on_ || effect < 1 || effect >= AFTERBURNER || loops(effect) || effect == THREAT) return;
  // Each shell of the cannon explodes, which must not add up.
  const auto same = std::count_if(voices_.begin(), voices_.end(), [&](const Voice& v) { return v.effect == effect && v.at < size_t(rate_) / 2; });
  if (voices_.size() >= MOST_VOICES) voices_.erase(voices_.begin());
  voices_.push_back({effect, 0, delay, 1 / float(1 + same)});
}

void Effects::follow(const uint8_t* ram, uint16_t program, size_t frames) {
  const uint8_t* d = ram + driver(program);
  const uint8_t *engine = d + CHANNEL[0], *other = d + CHANNEL[1];
  auto loop = [this](int effect) -> Loop& { return *std::find_if(loops_.begin(), loops_.end(), [&](const Loop& l) { return l.effect == effect; }); };

  // An explosion takes the engine's channel, which stays silent after it until the
  // next step of the game. The engine goes on here.
  const int playing = engine[PLAYING];
  quiet_ = playing ? 0 : quiet_ + frames;
  if (playing >= WIND && playing <= ENGINE_INSIDE) {
    for (int e : {WIND, ENGINE_OUTSIDE, ENGINE_INSIDE}) loop(e).to_gain = e == playing;
    float burner = 0;
    if (playing != WIND) {
      // The game sets the pitch by the throttle.
      const bool inside = playing == ENGINE_INSIDE;
      const float idle = inside ? 8700 : 3700, range = inside ? 4000 : 2000;
      const float throttle = std::clamp((idle - float(word(engine + PITCH))) / range, 0.f, 1.f);
      loop(playing).to_gain = .45f + .55f * throttle;
      loop(playing).to_rate = .65f + .5f * throttle;
      if (ram[(uint32_t(program) << 4) + FLAGS] & 2) burner = inside ? .7f : 1;
    }
    loop(AFTERBURNER).to_gain = burner;
  } else if (quiet_ > size_t(rate_) / 4) {
    for (int e : {WIND, ENGINE_OUTSIDE, ENGINE_INSIDE, AFTERBURNER}) loop(e).to_gain = 0;
  }
  loop(EJECT_ALARM).to_gain = other[PLAYING] == EJECT_ALARM;

  // The better an enemy aims, the faster it beeps. Each beep is a sound of its own.
  if (other[PLAYING] == THREAT) {
    const double period = 2 * 256 * 5 / TICKS / (other[STEP] + 1) * rate_;
    for (next_beep_ = std::min(next_beep_, period); next_beep_ < double(frames); next_beep_ += period) {
      if (voices_.size() >= MOST_VOICES) voices_.erase(voices_.begin());
      voices_.push_back({THREAT, 0, size_t(next_beep_), 1});
    }
  }
  next_beep_ = std::max(0., next_beep_ - double(frames));
}

void Effects::mix(const uint8_t* ram, uint16_t program, std::vector<int16_t>& audio, size_t frames) {
  follow(ram, program, frames);
  sum_.assign(frames, 0);
  for (Voice& v : voices_) {
    const std::vector<float>& sound = sounds_[size_t(v.effect)];
    const size_t first = std::min(v.delay, frames), n = std::min(frames - first, sound.size() - v.at);
    for (size_t i = 0; i < n; ++i) sum_[first + i] += LEVEL[v.effect] * v.gain * sound[v.at + i];
    v.at += n;
    v.delay -= first;
  }
  voices_.erase(std::remove_if(voices_.begin(), voices_.end(), [this](const Voice& v) { return v.at >= sounds_[size_t(v.effect)].size(); }), voices_.end());

  const float slow = 1 - std::exp(-1.f / (.12f * float(rate_)));
  for (Loop& l : loops_) {
    if (l.to_gain == 0 && l.gain < 1e-4f) { l.gain = 0; continue; }
    if (l.gain == 0) l.rate = l.to_rate;
    const std::vector<float>& sound = sounds_[size_t(l.effect)];
    const double length = double(sound.size());
    l.at = std::fmod(l.at, length);
    for (float& out : sum_) {
      l.gain += slow * (l.to_gain - l.gain);
      l.rate += slow * (l.to_rate - l.rate);
      const size_t at = std::min(size_t(l.at), sound.size() - 1), next = at + 1 < sound.size() ? at + 1 : 0;
      const float between = float(l.at - double(at));
      out += LEVEL[l.effect] * l.gain * (sound[at] + between * (sound[next] - sound[at]));
      if ((l.at += l.rate) >= length) l.at = std::fmod(l.at, length);
    }
  }

  // The game switches its effects off for a pause, and with Q.
  const float to = ram[driver(program) + SWITCH] ? 1 : 0, step = 1 / (.01f * float(rate_));
  for (size_t i = 0; i < frames; ++i) {
    volume_ += std::clamp(to - volume_, -step, step);
    // Straight up to 0.6; what is above gets rounded off instead of clipped.
    float v = sum_[i] * volume_;
    if (const float a = std::abs(v); a > .6f) v = std::copysign(.6f + .4f * std::tanh((a - .6f) / .4f), v);
    for (size_t c = 0; c < 2; ++c)
      audio[2 * i + c] = int16_t(std::clamp(audio[2 * i + c] + int(std::lround(v * 30000)), -32768, 32767));
  }
  if (to == 0 && volume_ == 0) voices_.clear();
}

}  // namespace pc
