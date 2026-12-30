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
      : rate_(float(sample_rate)), rumble_(rate_), roar_(rate_), hiss_(rate_), air_(rate_), rush_(rate_),
        deep_(rate_), mid_(rate_), crackle_(rate_), flicker_(rate_), whine_(rate_), beat_(rate_), over_(rate_),
        hum_(rate_), hum2_(rate_) {}

  // Goes to a state at once.
  void settle(const JetState& to) { now_ = to; }

  // The next sample, about -1 to 1.
  float next(const JetState& to) {
    // The turbine needs time to spin up; the rest follows faster.
    follow(now_.power, to.power, .5f);
    follow(now_.speed, to.speed, .3f);
    follow(now_.engine, to.engine, .12f);
    follow(now_.burner, to.burner, .18f);
    follow(now_.load, to.load, .4f);
    follow(view_, to.outside ? 1.f : 0.f, .05f);
    if (now_.engine < 1e-4f && now_.burner < 1e-4f) return 0;

    const float x = noise_(), y = noise_();
    const float pitch = std::clamp(.8f * now_.power + .3f * now_.speed, 0.f, 1.1f);
    const auto view = [this](float inside, float outside) { return inside + view_ * (outside - inside); };
    float v = 0;

    v += (.35f + .65f * now_.power) * view(2.1f, 2.3f) * rumble_.low(x, view(90, 110) + 110 * pitch, .7f);
    v += (.25f + .75f * now_.power) * view(.75f, .75f) * roar_.band(x, view(140, 260) + view(260, 480) * pitch, .6f);
    v += now_.power * view(.02f, .16f) * hiss_.high(x, 2600);
    // Two shafts that are almost equally fast, and their blades.
    const float hz = 480 + 1050 * pitch;
    const float whine = whine_(hz) + .6f * beat_(hz * 1.009f) + .35f * over_(hz * 2.02f);
    v += view(.022f, .045f) * (1.3f - .5f * now_.power) * whine;
    // Most of the bass is a steady tone, as deep noise alone flutters. Its octave is
    // for speakers that cannot play it.
    const float deep = 42 + 36 * pitch;
    v += (.6f + .4f * now_.power) * (view(.13f, .12f) * hum_(deep) + view(.08f, .08f) * hum2_(2.01f * deep));

    // The air along the canopy: louder and brighter with speed, and louder in hard turns.
    // Its gusts are slow and weak, or it flutters.
    const float rough = std::clamp(now_.load, 0.f, 3.f);
    const float gust = std::max(0.f, 1 + (9 + 4 * rough) * rush_.low(noise_(), 1));
    const float wind = std::min(1.5f, now_.speed * now_.speed * (1 + .35f * rough));
    v += wind * view(.5f, .2f) * gust * air_.band(y, 450 + 1300 * now_.speed, .7f);
    v *= now_.engine;

    if (now_.burner > 1e-4f) {
      const float burn = 3.2f * deep_.low(x, 110, .8f) * (1 + 2 * flicker_.low(y, 25)) + .7f * mid_.band(y, 480, .6f);
      v += now_.burner * view(.6f, .9f) * (std::tanh(1.6f * burn) + .5f * std::max(0.f, crackle_.band(x, 1500, .8f) - .5f));
    }
    return v;
  }

private:
  void follow(float& value, float to, float seconds) const { value += (to - value) / (seconds * rate_); }

  float rate_;
  JetState now_;
  float view_ = 0;
  Noise noise_{31};
  Filter rumble_, roar_, hiss_, air_, rush_, deep_, mid_, crackle_, flicker_;
  Tone whine_, beat_, over_, hum_, hum2_;
};

}  // namespace pc
