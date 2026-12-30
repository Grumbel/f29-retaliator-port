// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// How the pilot's head moves in the 3D cockpit, see motion.hpp.
#include "motion.hpp"

#include <cstdio>

namespace {

int failures = 0;
void check(bool ok, const char* what) {
  if (ok) return;
  std::fprintf(stderr, "motion_test: %s\n", what);
  ++failures;
}

struct Pilot {
  Motion motion;
  Flight flight;
  double time = 10, rate = 60;
  bool flying = true;
  Motion::Pose run(double seconds, double acceleration = 0, Jolts jolts = {}) {
    for (double end = time + seconds; time < end; time += 1 / rate) {
      flight.speed += float(acceleration / rate);
      motion.update(flight, jolts, 0, time, flying);
      jolts = {};
    }
    return motion.pose();
  }
};

double size(const Motion::Pose& p) {
  double most = 0;
  for (double v : p.pos) most = std::max(most, std::abs(v));
  for (double v : {p.pitch, p.yaw, p.roll}) most = std::max(most, std::abs(v));
  return most;
}

}  // namespace

int main() {
  Pilot p;
  p.flight.speed = 500;
  check(size(p.run(2)) < 1e-6, "the head moves in level flight");
  p.flight.g = 2.4f;
  const Motion::Pose up = p.run(2);
  check(up.pos[1] < -.02 && up.pos[1] > -.07 && up.pitch < 0, "a load does not press down");
  p.flight.g = -.4f;
  check(p.run(2).pos[1] > .02, "a negative load does not lift");
  p.flight.g = 1;
  p.run(2);
  check(p.run(1, 60).pos[2] < -.02, "acceleration does not press back");
  check(p.run(2, -60).pos[2] > .02, "braking does not throw ahead");
  check(size(p.run(3)) < 1e-3, "the head does not come back");

  p.run(.1, 0, {.shock = 1});
  check(p.motion.shaking() > .5, "a hit does not shake");
  p.run(2);
  check(p.motion.shaking() < .01, "the shaking does not end");
  p.flight.burner = true;
  p.run(1);
  check(p.motion.shaking() > .05 && size(p.motion.pose()) < .02, "the afterburner does not shake a little");
  p.flight.damaged = true;
  p.run(.05);
  check(p.motion.shaking() > .7, "damage is not felt");
  p.flying = false;
  p.run(1);
  check(p.motion.shaking() < .001, "it shakes while the game is paused");

  // Everything at once stays within the cockpit.
  p.flying = true;
  p.flight.stall = p.flight.damaged = p.flight.ground = true;
  p.flight.g = 9;
  double most = 0;
  for (int i = 0; i < 200; ++i) most = std::max(most, size(p.run(.02, 300, {.shock = 1, .cannon = true})));
  check(most < .16, "the head leaves the cockpit");

  // The same at any frame rate.
  const auto at = [](double rate) {
    Pilot q;
    q.rate = rate;
    q.run(.5);
    q.flight.g = 3;
    return q.run(1).pos[1];
  };
  check(std::abs(at(50) - at(200)) < 2e-3, "it depends on the frame rate");

  // Another place in time: no jump from what was before.
  p.flight = {};
  p.time += 100;
  p.run(.01);
  check(size(p.motion.pose()) < 1e-6, "a savestate is felt");
  return failures != 0;
}
