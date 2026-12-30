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
        growl_(rate_), scream_(rate_), wall_(rate_), wall2_(rate_), deep_(rate_), mid_(rate_), crackle_(rate_), gust_(rate_), air_(rate_), rush_(rate_), body_(rate_),
        bay_(rate_), strut_(rate_), slot_(rate_), shake_(rate_), torn_(rate_), blast_(rate_), rip_(rate_),
        buffet_(rate_),
        even_(rate_, .02f), even2_(rate_, .02f), even3_(rate_, .02f), even4_(rate_, .05f), even5_(rate_, .02f), even6_(rate_, .1f), even7_(rate_, .02f),
        whine_(rate_), over_(rate_) {}

  // Goes to a state at once.
  void settle(const JetState& to) { now_ = to; }

  // Separate, but before both are blurred into one sound.
  void set_volumes(float engine, float wind) { engine_volume_ = engine; wind_volume_ = wind; }

  // The next sample, about -1 to 1 at volumes of 1.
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
    follow(now_.height, to.height, .5f);
    follow(now_.gear, to.gear, .8f);
    follow(now_.flaps, to.flaps, .5f);
    follow(now_.brakes, to.brakes, .2f);
    follow(view_, to.outside ? 1.f : 0.f, .05f);
    // Engine and air are made of the same noise, and are driven and muffled together,
    // so that they blur into one sound.
    const float x = noise_();
    float v = 0;
    if (now_.engine > 1e-4f) v += engine_volume_ * now_.engine * engine(x, surge);
    if (now_.air > 1e-4f) v += wind_volume_ * now_.air * wind(x);
    v = 6 * std::tanh(v / 6);
    if (now_.burner > 1e-4f) v += engine_volume_ * now_.burner * burner(light);
    // The cockpit lets through the deep part, and more the faster the air is outside.
    const float hz = view(700 + 2600 * std::min(1.f, 2 * wind_volume_) * now_.air * std::min(now_.speed, 1.2f), 5500);
    v = view(1, 1.5f) * wall2_.low(wall_.low(v, hz), hz);
    return v;
  }

private:
  void follow(float& value, float to, float seconds) const { value += (to - value) / (seconds * rate_); }
  float view(float inside, float outside) const { return inside + view_ * (outside - inside); }

  float engine(float x, float surge) {
    const float power = now_.power;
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

    const float loud = .4f + .6f * power + .4f * surge;
    return loud * ((1 + .5f * surge) * 1.15f * bass + .5f * roar + (view_ > 1e-3f ? view_ * blast(pitch) : 0));
  }

  // What the cockpit keeps out: the exhaust itself, torn apart. Its crackle rides on
  // the peaks of the pressure. More treble alone would only be a hiss.
  float blast(float pitch) {
    const float push = even7_(blast_.low(noise_(), 130 + 170 * pitch, .8f));
    const float rip = std::tanh(6 * rip_.low(noise_(), 700 + 900 * pitch, .7f));
    return 1.7f * std::tanh(2.5f * push) + (.5f + 1.1f * now_.power) * rip * std::max(0.f, push);
  }

  float burner(float light) {
    const float x = noise_();
    const float deep = std::tanh((1.5f + light) * even2_(deep_.low(x, 85, .8f)));
    const float burn = std::tanh(2.8f * mid_.low(x, 700, .6f));
    // Shocks in the exhaust, which only go one way.
    const float crackle = std::max(0.f, crackle_.band(noise_(), 1100, .7f) - .28f);
    return (1.6f + .6f * light) * deep + .9f * burn + 2 * crackle;
  }

  // Around the whole plane, not only through a gap: most of it is deep and driven,
  // and what is bright only lies on top, or it sounds like an air hose. It gets a lot
  // louder with speed. Its turbulence is too fast to be heard as flutter.
  float wind(float x) {
    const float speed = now_.speed, rough = std::clamp(now_.load, 0.f, 3.f);
    if (speed < 1e-3f) return 0;
    // Thin air far up is quiet. Just above the ground it is loudest, and comes back from it.
    const float height = std::max(0.f, now_.height);
    const float dense = std::exp((10000 - height) / 25000) * (1 + .4f * std::exp(-height / 400));
    const float loud = std::min(1.7f, speed * std::sqrt(speed) * (1 + .25f * rough));
    const float bass = std::tanh(1.8f * even3_(buffet_.low(x, 60 + 60 * speed, .8f) + .5f * body_.band(noise_(), 120 + 80 * speed, .7f)));
    const float turbulence = 1 + (.16f + .05f * rough) * std::tanh(even4_(gust_.band(noise_(), 30 + 50 * speed, 1.5f)));
    const float air = 3.2f * air_.low(x, 300 + 700 * speed, .6f) + .9f * speed * rush_.band(x, 900 + 1900 * speed, .5f);
    // Brakes and gear shake the plane, about 20 times a second.
    const float shake = std::tanh(even6_(shake_.band(noise_(), 20, 2)));
    const float shaken = 1 + (.55f * now_.brakes + .3f * now_.gear) * shake;
    return dense * shaken * (loud * (2.6f * bass + view(.85f, .6f) * turbulence * std::tanh(1.5f * air)) + drag(x));
  }

  // What hangs out into the air. It is used at low speed, where it must be heard too.
  float drag(float x) {
    if (now_.gear + now_.flaps + now_.brakes < 1e-3f) return 0;
    const float loud = 3 * now_.speed / (now_.speed + .5f), y = noise_();
    // The wheels and their open bays rumble, the flaps roar, and the brakes tear at the air.
    const float gear = std::tanh(1.5f * even5_(bay_.band(y, 75 + 50 * now_.speed, 1.2f))) + 2.5f * strut_.band(x, 420 + 500 * now_.speed, 1.5f);
    const float flaps = 3 * slot_.band(x, 230 + 260 * now_.speed, .8f);
    const float brakes = std::tanh(4 * torn_.low(y, 330 + 500 * now_.speed, .8f));
    return loud * (1.3f * now_.gear * gear + 2.2f * now_.flaps * flaps + 2.8f * now_.brakes * brakes);
  }

  float saw(float hz) {
    phase_ += hz / rate_;
    phase_ -= std::floor(phase_);
    return 2 * phase_ - 1;
  }

  static constexpr size_t PAST = 1024;
  float rate_;
  JetState now_;
  float engine_volume_ = 1, wind_volume_ = 1, view_ = 0, phase_ = 0;
  std::array<float, PAST> past_{};
  size_t at_ = PAST;
  Noise noise_{31};
  Filter weight_, chest_, roar_, tear_, jitter_, growl_, scream_, wall_, wall2_, deep_, mid_, crackle_, gust_, air_, rush_, body_, bay_, strut_, slot_, shake_, torn_, blast_, rip_, buffet_;
  Leveler even_, even2_, even3_, even4_, even5_, even6_, even7_;
  Tone whine_, over_;
};

}  // namespace pc
