// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// Steps of the game must be shown at an even speed, see step_clock.hpp.
#include "step_clock.hpp"

#include <algorithm>
#include <cstdio>
#include <deque>
#include <utility>

namespace {

int failures = 0;
void check(bool ok, const char* what) {
  if (ok) return;
  std::fprintf(stderr, "step_clock_test: %s\n", what);
  ++failures;
}

struct Speeds { double least = 1e9, most = 0; };

// Moves by 1 in each frame. A step comes every `frames` frames, or one more after
// each `late` steps, and has a length in whole ticks.
Speeds fly(double tick, int frames, int late) {
  StepClock clock;
  std::deque<std::pair<double, double>> steps;  // time, place
  Speeds speeds;
  double even = 0;
  double place = 0, before = 0;
  double last = 0;
  int next = 0, count = 0, turns = 0;
  for (int now = 0; now < 2000; ++now) {
    if (now == next) {
      const double length = std::floor(now / tick) * tick - place;
      if (!clock.add(now, length)) steps.clear();
      // What goes on by 1 in each step, at the time the step is shown.
      const double turned = turns++ + clock.ahead();
      if (now > 1000 && !late) check(std::abs((turned - even) * frames / (clock.time() - last) - 1) < .02, "turning is not even");
      even = turned;
      last = clock.time();
      place += length;
      steps.push_back({clock.time(), place});
      next += frames + (late && ++count % late == 0);
    }
    const double shown = clock.shown(now + .5);
    double at = steps.back().second;
    for (size_t i = 1; i < steps.size(); ++i)
      if (steps[i - 1].first <= shown && shown < steps[i].first)
        at = std::lerp(steps[i - 1].second, steps[i].second, (shown - steps[i - 1].first) / (steps[i].first - steps[i - 1].first));
    if (now > 1000) {
      speeds.least = std::min(speeds.least, at - before);
      speeds.most = std::max(speeds.most, at - before);
    }
    before = at;
  }
  return speeds;
}

void even(const char* what, Speeds s) {
  std::printf("%s: speed %.3f to %.3f\n", what, s.least, s.most);
  check(s.least > .85 && s.most < 1.15, what);
}

}  // namespace

int main() {
  even("one or two ticks in each frame", fly(.7008, 1, 0));
  even("steps of two frames", fly(.7008, 2, 0));
  even("steps that are late at times", fly(.7008, 1, 7));

  StepClock clock;
  check(!clock.add(10, 1), "the first step follows nothing");
  check(clock.add(11, 1), "the second step does not follow");
  check(!clock.add(40, 1), "a step after a pause follows");
  check(clock.time() == 40, "a pause is not left out");
  clock.stop();
  clock.add(100, 0);
  for (int i = 1; i < 100; ++i) clock.add(100 + 5 * i, 0);
  check(std::abs(clock.time() - 595) < .1 && std::abs(clock.ahead()) < .01, "steps of unknown length are not even");
  clock.stop();
  check(!clock.add(41, 1), "a step follows after a stop");
  return failures ? 1 : 0;
}
