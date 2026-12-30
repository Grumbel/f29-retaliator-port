// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// The new sound effects, made of filtered noise and a few tones. They are the
// same at each start.
#include "pc/jet.hpp"

#include <algorithm>
#include <cmath>

namespace pc {

namespace {

// 1 until `t` is 0, and then down.
float decay(float t, float seconds) { return t < 0 ? 1 : std::exp(-t / seconds); }
float attack(float t, float seconds) { return std::clamp(t / seconds, 0.f, 1.f); }
float glide(float from, float to, float t) { return from * std::pow(to / from, std::clamp(t, 0.f, 1.f)); }

void normalize(std::vector<float>& s, float peak) {
  float most = 1e-9f;
  for (float v : s) most = std::max(most, std::abs(v));
  for (float& v : s) v *= peak / most;
}

class Synth {
public:
  Synth(int effect, int rate) : effect_(effect), rate_(float(rate)) {}

  std::vector<float> make() {
    switch (effect_) {
      case Effects::WIND: return wind();
      case Effects::ENGINE_OUTSIDE: return jet({.outside = true, .engine = 1, .air = 1, .power = 1, .speed = .7f});
      case Effects::ENGINE_INSIDE: return jet({.engine = 1, .air = 1, .power = 1, .speed = .7f});
      case Effects::AFTERBURNER: return jet({.burner = 1});
      case Effects::EJECT_ALARM: return eject_alarm();
      case Effects::THREAT: return notes({{1650, 0}}, .05f, .02f);
      case 5: return notes({{880, 0}}, .09f, .05f);
      case 6: case 7: case 8: case 9: case 10: case 11: case 12: case 13: return explosion(13 - effect_, 2.6f, 1);
      case 14: return notes({{950, 0}, {640, .12f}, {950, .24f}, {640, .36f}}, .11f, .05f, .5f);
      case 15: return click(1900, 3100, .035f);
      case 16: return notes({{1500, 0}}, .035f, .012f);
      case 17: return click(700, 1250, .02f);
      case 18: return notes({{1250, 0}, {1250, .09f}, {1870, .18f}}, .07f, .05f);
      case 19: return cannon();
      case 20: return flare();
      case 21: return launch();
      case 22: return notes({{523, 0}, {415, .13f}, {311, .26f}}, .12f, .18f, .2f);
      case 23: return notes({{415, 0}, {311, .13f}}, .1f, .12f, .2f);
      case 24: return notes({{659, 0}, {880, .11f}, {1319, .22f}}, .1f, .22f, .2f);
      case 25: return notes({{880, 0}, {1319, .1f}}, .08f, .14f, .2f);
      case 26: return touchdown();
      case 28: return explosion(0, 4.2f, 1.7f);
      case 29: return explosion(0, 9, 4);
      case 30: return notes({{392, 0}, {523, .16f}, {659, .32f}, {784, .48f}}, .15f, .5f, .15f);
      case Effects::GEAR: return mechanism(1.9f, 105, 1);
      case Effects::FLAPS: return mechanism(1.1f, 165, .35f);
      case Effects::BRAKES: return hydraulics();
      default: return {};
    }
  }

private:
  struct Note { float hz, at; };

  // Calls f(seconds) for each sample.
  template <class F> std::vector<float> shot(float seconds, F f, float peak = 1) {
    std::vector<float> s(size_t(seconds * rate_));
    for (size_t i = 0; i < s.size(); ++i) s[i] = f(float(i) / rate_) * std::min(1.f, float(s.size() - i) / (.02f * rate_));
    normalize(s, peak);
    return s;
  }

  // Noise is faded into its own start; tones must fit into the length.
  template <class N, class T> std::vector<float> loop(float seconds, N noise, T tones) {
    const size_t n = size_t(seconds * rate_), fade = size_t(.25f * rate_), settle = size_t(.1f * rate_);
    std::vector<float> s(n + fade);
    for (size_t i = 0; i < settle; ++i) noise(0);
    for (size_t i = 0; i < s.size(); ++i) s[i] = noise(float(i) / rate_);
    for (size_t i = 0; i < fade; ++i) {
      const float x = float(i) / float(fade) * TAU / 4;
      s[i] = s[i] * std::sin(x) + s[n + i] * std::cos(x);
    }
    s.resize(n);
    for (size_t i = 0; i < n; ++i) s[i] += tones(float(i) / rate_);
    normalize(s, 1);
    return s;
  }

  std::vector<float> notes(std::vector<Note> list, float length, float fall, float bright = .3f) {
    return shot(list.back().at + length + 4 * fall, [&](float t) {
      float v = 0;
      for (const Note& n : list) {
        const float at = t - n.at;
        if (at < 0) continue;
        const float w = TAU * n.hz * at;
        v += attack(at, .003f) * decay(at - length, fall) * (std::sin(w) + bright * std::sin(2 * w) + bright * .5f * std::sin(3 * w));
      }
      return v;
    });
  }

  std::vector<float> click(float first, float second, float between) {
    Filter a(rate_), b(rate_);
    return shot(.12f, [&](float t) {
      const float x = noise_();
      return a.band(x, first, 4) * decay(t, .004f) + b.band(x, second, 5) * decay(t - between, .006f) * (t >= between ? 1.f : 0.f);
    });
  }

  // `distance` 0 to 7. Far away only the low part is left, and it is quieter.
  std::vector<float> explosion(int distance, float seconds, float size) {
    const float far = float(distance) / 7;
    Filter body(rate_), rumble(rate_), crack(rate_), air(rate_), air2(rate_), slow(rate_);
    Tone boom(rate_);
    float debris = 0;
    return shot(seconds, [&](float t) {
      const float x = noise_();
      float v = 1.6f * body.low(x, glide(4200, 160, t / (.7f * size)), .8f) * decay(t, .28f * size);
      v += 5 * rumble.low(x, 110, .9f) * decay(t, .65f * size) * (1 + 4 * slow.low(noise_(), 9));
      v += .9f * boom(glide(85, 30, t / (.5f * size))) * decay(t, .3f * size);
      v += .8f * crack.high(x, 2500) * decay(t, .02f);
      if (noise_() > .9994f) debris = .5f;
      debris *= .997f;
      v += debris * x * decay(t, .5f * size);
      v = std::tanh(1.5f * v * attack(t, .002f + .05f * far));
      const float hz = glide(14000, 260, far);
      return air2.low(air.low(v, hz), hz);
    }, glide(1, .22f, far));
  }

  std::vector<float> cannon() {
    // A Gatling gun: about 80 shots a second, too many to tell apart.
    Filter low(rate_), high(rate_);
    return shot(.3f, [&](float t) {
      const float shot = std::fmod(t, 1 / 80.f), x = noise_();
      const float on = decay(t - .11f, .04f);
      const float bang = decay(shot, .004f);
      return std::tanh(2 * on * (low.low(x, 900, 1.2f) * (.35f + bang) + .5f * high.band(x, 2600, 1) * bang + .7f * std::sin(TAU * 80 * t) * (.3f + bang)));
    });
  }

  std::vector<float> flare() {
    Filter pop(rate_), hiss(rate_);
    return shot(.7f, [&](float t) {
      const float x = noise_();
      return 2 * pop.low(x, glide(1500, 200, t / .08f), 1) * decay(t, .035f) + .35f * attack(t, .02f) * hiss.high(x, 3000) * decay(t, .16f);
    });
  }

  std::vector<float> launch() {
    Filter roar(rate_), hiss(rate_), thump(rate_);
    return shot(2.2f, [&](float t) {
      const float x = noise_();
      const float hz = t < .18f ? glide(350, 2300, t / .18f) : glide(2300, 260, (t - .18f) / 1.6f);
      const float level = attack(t, .06f) * decay(t - .15f, .5f);
      return std::tanh(1.8f * level * roar.band(x, hz, .8f) + .25f * level * hiss.high(x, 3500) + 3 * thump.low(x, 140) * decay(t, .07f));
    });
  }

  std::vector<float> touchdown() {
    Filter skid(rate_), thump(rate_), slow(rate_);
    Tone tyre(rate_);
    return shot(.9f, [&](float t) {
      const float x = noise_(), wobble = 60 * slow.low(noise_(), 40);
      const float level = attack(t, .012f) * decay(t, .13f);
      return level * (skid.band(x, glide(2100, 1200, t / .4f), 3) + .3f * tyre(glide(1250, 850, t / .4f) + wobble)) +
             2.5f * thump.low(x, 120) * decay(t, .09f);
    });
  }

  // A hydraulic motor that runs for `seconds` and then something heavy that locks.
  std::vector<float> mechanism(float seconds, float hz, float weight) {
    Filter motor(rate_), oil(rate_), thump(rate_), metal(rate_), metal2(rate_);
    Tone gears(rate_), pump(rate_), body(rate_);
    // The doors open, and one leg after the other locks.
    const float at[3] = {0, seconds, seconds + .13f};
    return shot(seconds + .6f, [&](float t) {
      const float x = noise_();
      const float on = attack(t - .06f, .15f) * decay(t - seconds, .04f), load = 1 - .12f * attack(t, seconds);
      const float turn = pump(hz * load);
      float v = .16f * on * (motor.low(std::tanh(4 * turn) + .5f * gears(hz * 6.02f * load), 900) + .6f * oil.band(x, 1300, 1) * (1 + .5f * turn));
      float hit = 0, ring = 0;
      for (int i = 0; i < 3; ++i) {
        if (t < at[i]) continue;
        const float loud = i == 0 ? .6f : 1;
        hit += loud * decay(t - at[i], .06f);
        ring += loud * decay(t - at[i], .025f);
      }
      v += weight * (hit * (1.2f * body(62) + 7 * thump.low(x, 130, .9f)) + ring * (metal.band(x, 720, 6) + .7f * metal2.band(x, 1750, 8)));
      return std::tanh(1.5f * v);
    });
  }

  // The brakes are pushed out into the air at once.
  std::vector<float> hydraulics() {
    Filter push(rate_), thump(rate_);
    Tone body(rate_);
    return shot(.7f, [&](float t) {
      const float x = noise_();
      return std::tanh(1.4f * attack(t, .02f) * push.band(x, glide(500, 1100, t / .3f), 1) * decay(t - .12f, .1f) +
                       decay(t, .09f) * attack(t, .003f) * (body(58) + 5 * thump.low(x, 140, .9f)));
    });
  }

  std::vector<float> wind() {
    constexpr float LONG = 6;
    Filter a(rate_), b(rate_);
    return loop(LONG, [&](float t) {
      const float gust = std::sin(TAU * t / LONG) + .6f * std::sin(TAU * 3 * t / LONG + 1);
      const float x = noise_();
      return (1 + .06f * gust) * (a.band(x, 420 + 20 * gust, .7f) + .5f * b.band(x, 1100 + 50 * gust, .9f));
    }, [](float) { return 0.f; });
  }

  std::vector<float> jet(const JetState& state) {
    Jet jet{int(rate_)};
    jet.settle(state);
    return loop(4, [&](float) { return jet.next(state); }, [](float) { return 0.f; });
  }

  // A horn in the cockpit, and the wind around a plane out of control.
  std::vector<float> eject_alarm() {
    constexpr float LONG = 2;
    Filter a(rate_);
    float phase = 0;
    return loop(LONG, [&](float) { return .5f * a.band(noise_(), 900, 1); }, [&](float t) {
      // Four sweeps with a mean of 900 Hz, that is, 1800 periods.
      const float sweep = std::fmod(t, .5f) / .5f;
      phase += (600 + 600 * sweep) / rate_;
      const float v = std::sin(TAU * phase);
      const float edge = std::min(1.f, std::min(sweep, 1 - sweep) / .04f);
      return .5f * edge * (v + .35f * v * v * v);
    });
  }

  int effect_;
  float rate_;
  Noise noise_{uint32_t(effect_)};
};

}  // namespace

std::vector<float> Effects::synthesize(int effect, int sample_rate) { return Synth(effect, sample_rate).make(); }

}  // namespace pc
