// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// The sound of a jet engine, afterburner and the air around the plane, made sample
// by sample so that it can follow the flight. That throttle and airspeed set the
// pitch together, that the cockpit dampens it, and that it takes half a second to
// follow comes from the original sound of F/A-18 Interceptor.
#pragma once

#include "pc/effects.hpp"
#include "pc/sound_tools.hpp"

namespace pc {

class Jet {
public:
  explicit Jet(int sample_rate)
      : rate_(float(sample_rate)), weight_(rate_), roar_(rate_), tear_(rate_), wander_(rate_), growl_(rate_), scream_(rate_),
        wall_(rate_), deep_(rate_), mid_(rate_), crackle_(rate_), gust_(rate_), air_(rate_), rush_(rate_), buffet_(rate_),
        whine_(rate_), over_(rate_), sweep_(rate_) {}

  // Goes to a state at once.
  void settle(const JetState& to) { now_ = to; }

  // The next sample, about -1 to 1.
  float next(const JetState& to) {
    // What the throttle and afterburner are ahead of the engine: it is heard as a kick.
    const float surge = std::clamp(to.power - now_.power, 0.f, 1.f), light = std::clamp(to.burner - now_.burner, 0.f, 1.f);
    // The turbine needs time to spin up; the rest follows faster.
    follow(now_.power, to.power, .5f);
    follow(now_.speed, to.speed, .3f);
    follow(now_.engine, to.engine, .12f);
    follow(now_.air, to.air, .12f);
    follow(now_.burner, to.burner, .25f);
    follow(now_.load, to.load, .4f);
    follow(view_, to.outside ? 1.f : 0.f, .05f);
    float v = 0;
    if (now_.engine > 1e-4f) v += now_.engine * engine(surge);
    if (now_.burner > 1e-4f) v += now_.burner * burner(light);
    if (now_.air > 1e-4f) v += now_.air * wind();
    return v;
  }

private:
  void follow(float& value, float to, float seconds) const { value += (to - value) / (seconds * rate_); }
  float view(float inside, float outside) const { return inside + view_ * (outside - inside); }

  float engine(float surge) {
    const float power = now_.power, x = noise_();
    const float pitch = std::clamp(.8f * power + .3f * now_.speed, 0.f, 1.1f);

    // The exhaust: noise from deep to bright, driven until it is dense. Steady tones
    // instead of it sound like a fan.
    float v = (4.5f + 3 * surge) * weight_.low(x, 75 + 50 * pitch, .9f) + 2.8f * roar_.low(x, 260 + 640 * pitch, .6f) +
              1.1f * power * tear_.band(x, 1100 + 900 * pitch, .6f);
    // Two rough saws, slightly apart, with a pitch that is never quite still.
    const float hz = (44 + 48 * pitch) * (1 + 3 * wander_.low(noise_(), 6));
    v += (.17f + .3f * surge) * growl_.low(saw(saw_, hz) + saw(saw2_, hz * 1.007f), 150 + 450 * pitch, .9f);
    v = std::tanh((.9f + 1.5f * power + surge) * v);

    // The same sound over a second path that slowly gets longer and shorter: the
    // sweep of a jet that passes.
    past_[at_ % PAST] = v;
    const float back = rate_ * (.0022f + .0014f * sweep_(.11f) - .0006f * pitch);
    const size_t whole = size_t(back);
    const float part = back - float(whole);
    v += .6f * ((1 - part) * past_[(at_ - whole) % PAST] + part * past_[(at_ - whole - 1) % PAST]);
    ++at_;

    // The turbine is far above the hum of a fan, and mostly air at its pitch.
    const float turbine = 1300 + 2900 * pitch;
    v += view(.5f, .8f) * (.3f + .7f * power) * scream_.band(x, turbine, 9);
    v += view(.035f, .06f) * (whine_(turbine) + .5f * over_(turbine * 1.498f));
    return (.4f + .6f * power + .3f * surge) * .55f * wall_.low(v, view(3200, 11000));
  }

  float burner(float light) {
    const float x = noise_();
    const float burn = (6 + 6 * light) * deep_.low(x, 100, .8f) + 1.4f * mid_.low(x, 700, .6f);
    // Shocks in the exhaust, which only go one way.
    const float crackle = std::max(0.f, crackle_.band(noise_(), 1100, .7f) - .28f);
    return view(1, 1.15f) * (std::tanh(2 * burn) + 2 * crackle);
  }

  // Along the canopy: with speed it gets a lot louder and rises from a murmur to a
  // roar with a hiss. Its gusts are weak, or it flutters.
  float wind() {
    const float speed = now_.speed, rough = std::clamp(now_.load, 0.f, 3.f), x = noise_();
    const float loud = std::min(1.6f, speed * speed * (1 + .3f * rough));
    if (loud < 1e-5f) return 0;
    const float gust = std::max(0.f, 1 + (9 + 4 * rough) * gust_.low(noise_(), 1));
    return view(1.7f, .9f) * loud * gust *
           (.75f * air_.band(x, 350 + 1900 * speed, .6f) + .4f * speed * rush_.band(x, 1500 + 4000 * speed, .7f) + 1.2f * buffet_.low(x, 90 + 160 * speed, .7f));
  }

  float saw(float& phase, float hz) const {
    phase += hz / rate_;
    phase -= std::floor(phase);
    return 2 * phase - 1;
  }

  static constexpr size_t PAST = 1024;
  float rate_;
  JetState now_;
  float view_ = 0, saw_ = 0, saw2_ = .3f;
  std::array<float, PAST> past_{};
  size_t at_ = PAST;
  Noise noise_{31};
  Filter weight_, roar_, tear_, wander_, growl_, scream_, wall_, deep_, mid_, crackle_, gust_, air_, rush_, buffet_;
  Tone whine_, over_, sweep_;
};

}  // namespace pc
