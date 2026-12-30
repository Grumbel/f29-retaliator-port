// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// Playing the new sound effects; synth.cpp makes them.
#include "pc/jet.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace pc {

namespace {

// Offsets in the segment of the driver. A channel has 25 bytes.
constexpr uint32_t CHANNEL[2] = {0xE2A, 0xE43}, SWITCH = 0xE62;
constexpr uint32_t PLAYING = 2, STEP = 0xD;  // in a channel
// In the segment of the program.
constexpr uint32_t FLAGS = 0xFB3A, THROTTLE = 0xB43A, SPEED = 0xAE68, LOAD = 0xAB64, VIEW = 0xA720,
                   HEIGHT = 0x5115, POSITION = 0x3984, BRAKES_OUT = 0xFF7D, FLAPS_OUT = 0xFF7E, GEAR_OUT = 0xFF7F;  // these three: bit 1
constexpr double TICKS = 505;  // of the driver, per second
constexpr size_t MOST_VOICES = 16;
constexpr int KEY = 16;

constexpr const char* NAMES[Effects::COUNT] = {
  nullptr, "wind", "engine-outside", "engine-inside", "threat", "autopilot",
  "explosion-1-farthest", "explosion-2", "explosion-3", "explosion-4", "explosion-5", "explosion-6",
  "explosion-7", "explosion-8-nearest", "stall", "switch", "key", "select", "lock", "cannon",
  "chaff-flare", "missile-launch", "opponent-hits-target", "opponent-hits", "hit-target", "hit",
  "touchdown", "eject-alarm", "crash", "nuke", "mission-end", "afterburner",
  "gear", "flaps", "brakes"};

// How loud, next to each other. Explosions are already quieter in the distance.
constexpr float LEVEL[Effects::COUNT] = {
  0, .08f, .22f, .16f, .20f, .10f, .60f, .60f, .60f, .60f, .60f, .60f, .60f, .60f, .22f, .16f, .14f, .14f, .20f, .42f,
  .35f, .50f, .22f, .22f, .22f, .22f, .35f, .30f, .75f, .85f, .25f, .24f, .42f, .26f, .34f};
constexpr float JET_LEVEL = .14f;

// Made while they play, unless the user has replaced them.
bool jet(int effect) { return effect == Effects::ENGINE_OUTSIDE || effect == Effects::ENGINE_INSIDE || effect == Effects::AFTERBURNER; }

// Happens outside of the plane, and is muffled in the cockpit.
bool muffled(int effect) { return (effect >= 6 && effect <= 13) || (effect >= 19 && effect <= 21); }

// The others are of the cockpit and the plane.
bool weapon(int effect) { return muffled(effect) || effect == 28 || effect == 29; }

uint16_t word(const uint8_t* p) { return uint16_t(p[0] | p[1] << 8); }

}  // namespace

Effects::Effects(int sample_rate) : rate_(sample_rate), canopy_(float(sample_rate)) {}
Effects::~Effects() = default;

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
    if (sounds_[size_t(i)].empty() && !jet(i)) sounds_[size_t(i)] = synthesize(i, rate_);
}

void Effects::replace(int effect, std::vector<float> samples) {
  if (effect < 1 || effect >= COUNT || samples.empty()) return;
  forget();
  sounds_[size_t(effect)] = std::move(samples);
  replaced_[size_t(effect)] = true;
}

void Effects::forget() {
  voices_.clear();
  for (Loop& l : loops_) l = {l.effect};
  jet_ = std::make_unique<Jet>(rate_);
  flight_ = {};
  moving_ = 0;
  levers_ = -1;
  key_ = 0;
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
  if (effect == KEY) key_ = size_t(rate_) / 3;
  // 0 ends what is on the channel. Here only loops need that, and follow() sees it.
  if (!on_ || effect < 1 || effect >= AFTERBURNER || loops(effect) || effect == THREAT) return;
  // Each shell of the cannon explodes, which must not add up.
  const auto same = std::count_if(voices_.begin(), voices_.end(), [&](const Voice& v) { return v.effect == effect && v.at < size_t(rate_) / 2; });
  if (voices_.size() >= MOST_VOICES) voices_.erase(voices_.begin());
  voices_.push_back({effect, 0, delay, 1 / float(1 + same)});
}

// Speed and altitude stay as they were after a crash and in the menus, but the plane
// stands still there. It moves with the steps of the game, less often than this is called.
bool Effects::moving(const uint8_t* game, size_t frames) {
  const bool moved = !std::equal(position_.begin(), position_.end(), game + POSITION);
  std::copy_n(game + POSITION, position_.size(), position_.begin());
  if (moved && levers_ >= 0) moving_ = size_t(rate_) * 2 / 5;
  else moving_ -= std::min(moving_, frames);
  return moving_ > 0;
}

void Effects::levers(const uint8_t* game, size_t frames) {
  const bool gear = game[GEAR_OUT] & 2, flaps = game[FLAPS_OUT] & 2, brakes = game[BRAKES_OUT] & 2;
  flight_.gear = gear;
  flight_.flaps = flaps;
  flight_.brakes = brakes;
  // The game has no sound for them. It also sets them when a mission starts, but the
  // sound of a key comes only before those that the pilot moves.
  const int now = gear | flaps << 1 | brakes << 2, moved = levers_ < 0 || !key_ ? 0 : now ^ levers_;
  for (int i = 0; i < 3; ++i)
    if (moved >> i & 1) voices_.push_back({GEAR + i, 0, 0, 1});
  levers_ = now;
  key_ -= std::min(key_, frames);
}

void Effects::follow(const uint8_t* ram, uint16_t program, size_t frames) {
  const uint8_t* d = ram + driver(program);
  const uint8_t *engine = d + CHANNEL[0], *other = d + CHANNEL[1];
  auto loop = [this](int effect) -> Loop& { return *std::find_if(loops_.begin(), loops_.end(), [&](const Loop& l) { return l.effect == effect; }); };

  const uint8_t* game = ram + (uint32_t(program) << 4);
  flight_.outside = game[VIEW] >= 4;  // 0 to 3 look out of the cockpit

  const bool moves = moving(game, frames);
  levers(game, frames);
  flight_.power = std::min(1.f, float(word(game + THROTTLE)) / 500);
  flight_.speed = std::min(1.5f, float(word(game + SPEED)) / 6400);
  flight_.height = 4 * float(int16_t(word(game + HEIGHT))) - 80;  // as the HUD shows it
  flight_.load = std::abs(float(int8_t(game[LOAD])) / 10 - 1);

  // An explosion takes the engine's channel, which stays silent after it until the
  // next step of the game. The engine goes on here.
  const int playing = engine[PLAYING];
  quiet_ = playing ? 0 : quiet_ + frames;
  if (playing >= WIND && playing <= ENGINE_INSIDE) {
    const bool burner = playing != WIND && game[FLAGS] & 2;
    flight_.engine = playing != WIND && !replaced_[size_t(playing)];
    flight_.burner = burner && !replaced_[AFTERBURNER];

    // Sounds that repeat are played faster instead.
    for (int e : {ENGINE_OUTSIDE, ENGINE_INSIDE}) loop(e).to_gain = 0;
    if (playing != WIND && replaced_[size_t(playing)]) {
      loop(playing).to_gain = .45f + .55f * flight_.power;
      loop(playing).to_rate = .65f + .4f * flight_.power + .15f * flight_.speed;
    }
    loop(AFTERBURNER).to_gain = !burner || !replaced_[AFTERBURNER] ? 0 : flight_.outside ? 1 : .7f;
  } else if (quiet_ > size_t(rate_) / 4) {
    for (int e : {ENGINE_OUTSIDE, ENGINE_INSIDE, AFTERBURNER}) loop(e).to_gain = 0;
    flight_.engine = flight_.burner = 0;
  }

  // The game ends its engine without throttle, and has wind only on a parachute and
  // for a few other cases. Here there is wind as long as the plane flies.
  const bool parachute = game[VIEW] >= 0xC, wind = moves && !parachute;
  flight_.air = wind && !replaced_[WIND];
  Loop& air = loop(WIND);
  air.to_gain = parachute ? playing == WIND : wind && replaced_[WIND] ? .4f + .6f * std::min(1.f, flight_.speed) : 0;
  if (air.to_gain > 0) air.to_rate = parachute ? 1 : .7f + .6f * flight_.speed;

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
  far_.assign(frames, 0);
  for (Voice& v : voices_) {
    const std::vector<float>& sound = sounds_[size_t(v.effect)];
    std::vector<float>& to = muffled(v.effect) ? far_ : sum_;
    const size_t first = std::min(v.delay, frames), n = std::min(frames - first, sound.size() - v.at);
    const float level = LEVEL[v.effect] * v.gain * (weapon(v.effect) ? volumes_.weapons : volumes_.cockpit);
    for (size_t i = 0; i < n; ++i) to[first + i] += level * sound[v.at + i];
    v.at += n;
    v.delay -= first;
  }
  voices_.erase(std::remove_if(voices_.begin(), voices_.end(), [this](const Voice& v) { return v.at >= sounds_[size_t(v.effect)].size(); }), voices_.end());

  jet_->set_volumes(volumes_.engine, volumes_.wind);
  for (size_t i = 0; i < frames; ++i) {
    outside_ += ((flight_.outside ? 1.f : 0.f) - outside_) / (.05f * float(rate_));
    sum_[i] += canopy_.low(far_[i], 1000 + 14000 * outside_) + JET_LEVEL * jet_->next(flight_);
  }

  const float slow = 1 - std::exp(-1.f / (.12f * float(rate_)));
  for (Loop& l : loops_) {
    if (l.to_gain == 0 && l.gain < 1e-4f) { l.gain = 0; continue; }
    if (l.gain == 0) l.rate = l.to_rate;
    const std::vector<float>& sound = sounds_[size_t(l.effect)];
    const double length = double(sound.size());
    const float level = LEVEL[l.effect] * (l.effect == EJECT_ALARM ? volumes_.cockpit : (l.effect == WIND ? volumes_.wind : volumes_.engine) / .6f);
    l.at = std::fmod(l.at, length);
    for (float& out : sum_) {
      l.gain += slow * (l.to_gain - l.gain);
      l.rate += slow * (l.to_rate - l.rate);
      const size_t at = std::min(size_t(l.at), sound.size() - 1), next = at + 1 < sound.size() ? at + 1 : 0;
      const float between = float(l.at - double(at));
      out += level * l.gain * (sound[at] + between * (sound[next] - sound[at]));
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
