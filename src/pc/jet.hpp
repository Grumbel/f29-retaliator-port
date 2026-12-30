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
      : rate_(float(sample_rate)), weight_(rate_), chest_(rate_), roar_(rate_), tear_(rate_), jitter_(rate_),
        growl_(rate_), scream_(rate_), wall_(rate_), wall2_(rate_), canopy_(rate_), deep_(rate_), mid_(rate_), crackle_(rate_), gust_(rate_), air_(rate_), rush_(rate_), buffet_(rate_),
        even_(rate_, .02f), even2_(rate_, .02f), whine_(rate_), over_(rate_) {}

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
    // The cockpit lets through the deep part, and more of the wind, which is right outside.
    const float hz = view(700, 15000);
    v = wall2_.low(wall_.low(v, hz), hz);
    if (now_.air > 1e-4f) v += canopy_.low(now_.air * wind(), view(2200, 15000));
    return v;
  }

private:
  void follow(float& value, float to, float seconds) const { value += (to - value) / (seconds * rate_); }
  float view(float inside, float outside) const { return inside + view_ * (outside - inside); }

  float engine(float surge) {
    const float power = now_.power, x = noise_();
    const float pitch = std::clamp(.8f * power + .3f * now_.speed, 0.f, 1.1f);

    // At a constant speed nothing may go up and down: no sweeps, no tones that beat,
    // and the bass is held at one level. Steady tones instead would sound like a fan.
    const float deep = weight_.low(x, 62 + 34 * pitch, .8f), chest = chest_.band(noise_(), 115 + 60 * pitch, .7f);
    const float bass = std::tanh(1.3f * even_(1.5f * deep + chest));

    // The exhaust: noise from deep to bright, driven until it is dense, with a rough saw.
    const float hz = (44 + 48 * pitch) * (1 + 1.5f * jitter_.low(noise_(), 60));
    float roar = 2.8f * roar_.low(x, 260 + 640 * pitch, .6f) + 1.1f * power * tear_.band(x, 1100 + 900 * pitch, .6f) +
                 (.2f + .3f * surge) * growl_.low(saw(hz), 150 + 450 * pitch, .9f);
    roar = std::tanh((.9f + 1.5f * power + surge) * roar);
    // Again over a second path, which gets shorter as the engine spins up.
    past_[at_ % PAST] = roar;
    const float back = rate_ * (.0030f - .0014f * pitch);
    const size_t whole = size_t(back);
    const float part = back - float(whole);
    roar += .5f * ((1 - part) * past_[(at_ - whole) % PAST] + part * past_[(at_ - whole - 1) % PAST]);
    ++at_;

    // The turbine is far above the hum of a fan, and mostly air at its pitch.
    const float turbine = 1300 + 2900 * pitch;
    roar += .8f * (.3f + .7f * power) * scream_.band(x, turbine, 5) + .06f * (whine_(turbine) + .5f * over_(turbine * 1.5f));

    return (.4f + .6f * power + .4f * surge) * ((1 + .5f * surge) * view(1.15f, 1.05f) * bass + .5f * roar);
  }

  float burner(float light) {
    const float x = noise_();
    const float deep = std::tanh((1.5f + light) * even2_(deep_.low(x, 85, .8f)));
    const float burn = std::tanh(2.8f * mid_.low(x, 700, .6f));
    // Shocks in the exhaust, which only go one way.
    const float crackle = std::max(0.f, crackle_.band(noise_(), 1100, .7f) - .28f);
    return (1.1f + .5f * light) * deep + .6f * burn + 2 * crackle;
  }

  // Along the canopy: with speed it gets a lot louder and rises from a murmur to a
  // roar with a hiss. Its gusts are weak, or it flutters.
  float wind() {
    const float speed = now_.speed, rough = std::clamp(now_.load, 0.f, 3.f), x = noise_();
    const float loud = std::min(1.6f, speed * speed * (1 + .3f * rough));
    if (loud < 1e-5f) return 0;
    const float gust = std::max(0.f, 1 + (6 + 5 * rough) * gust_.low(noise_(), 1));
    return view(3.4f, 1.3f) * loud * gust *
           (.75f * air_.band(x, 350 + 1900 * speed, .6f) + .4f * speed * rush_.band(x, 1500 + 4000 * speed, .7f) + 1.2f * buffet_.low(x, 90 + 160 * speed, .7f));
  }

  float saw(float hz) {
    phase_ += hz / rate_;
    phase_ -= std::floor(phase_);
    return 2 * phase_ - 1;
  }

  static constexpr size_t PAST = 1024;
  float rate_;
  JetState now_;
  float view_ = 0, phase_ = 0;
  std::array<float, PAST> past_{};
  size_t at_ = PAST;
  Noise noise_{31};
  Filter weight_, chest_, roar_, tear_, jitter_, growl_, scream_, wall_, wall2_, canopy_, deep_, mid_, crackle_, gust_, air_, rush_, buffet_;
  Leveler even_, even2_;
  Tone whine_, over_;
};

}  // namespace pc
