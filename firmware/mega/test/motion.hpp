// Describes what a rider's torso goes through, as acceleration in the vest's frame:
// x forward, y left, z up along the spine, in g. All of it is synthetic. The shapes
// and sizes are plausible, not recorded.
#pragma once

#include <math.h>

#include <vector>

struct Vec {
  double x, y, z;
};

inline Vec operator+(Vec a, Vec b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Vec operator*(Vec a, double k) { return {a.x * k, a.y * k, a.z * k}; }
inline Vec unit(Vec v) { return v * (1 / sqrt(v.x * v.x + v.y * v.y + v.z * v.z)); }

constexpr double RAD = M_PI / 180;

// What an accelerometer reads at rest in each posture.
inline Vec leaning(double forwardDeg, double leftDeg = 0) {
  return {-sin(forwardDeg * RAD) * cos(leftDeg * RAD), -sin(leftDeg * RAD),
          cos(forwardDeg * RAD) * cos(leftDeg * RAD)};
}
const Vec UPRIGHT = leaning(0);
const Vec CROUCHED = leaning(45);
const Vec PRONE = leaning(90);
const Vec ON_SIDE = leaning(0, 90);
const Vec UP = {0, 0, 1};

struct Motion {
  struct Pose { double t; Vec up; double takes; };             // turns to `up`
  struct Hit { double t, ms, g; Vec direction; };              // half-sine on top of gravity
  struct Push { double from, to; Vec g; };                     // steady force
  struct Fall { double from, to; };                            // weightless
  struct Shake { double from, to, rmsG; };                     // road or engine
  struct Sway { double from, to, degrees, seconds; };          // the rider moving about

  std::vector<Pose> poses;
  std::vector<Hit> hits;
  std::vector<Push> pushes;
  std::vector<Fall> falls;
  std::vector<Shake> shakes;
  std::vector<Sway> sways;

  Vec at(double t) const {
    Vec up = poses.empty() ? UPRIGHT : poses.front().up;
    for (const Pose &pose : poses) {
      if (t >= pose.t) {
        const double part = pose.takes > 0 ? fmin(1, (t - pose.t) / pose.takes) : 1;
        up = unit(up * (1 - part + 1e-6) + pose.up * part);
      }
    }
    for (const Sway &sway : sways) {
      if (t >= sway.from && t < sway.to) {
        const double angle = sway.degrees * RAD;
        up = unit(up + Vec{angle * sin(2 * M_PI * t / sway.seconds),
                           angle * sin(2 * M_PI * t / (sway.seconds * 1.7)), 0});
      }
    }

    Vec a = up;
    for (const Fall &fall : falls) {
      if (t >= fall.from && t < fall.to) {
        a = a * 0.05;
      }
    }
    for (const Push &push : pushes) {
      if (t >= push.from && t < push.to) {
        a = a + push.g;
      }
    }
    for (const Hit &hit : hits) {
      const double phase = (t - hit.t) * 1000 / hit.ms;
      if (phase >= 0 && phase < 1) {
        a = a + unit(hit.direction) * (hit.g * sin(M_PI * phase));
      }
    }
    for (const Shake &shake : shakes) {
      if (t >= shake.from && t < shake.to) {
        // Unrelated frequencies on three axes; the amplitudes add up to rmsG overall.
        const double k = shake.rmsG * sqrt(2.0 / 6);
        a = a + Vec{sin(2 * M_PI * 11.3 * t) + sin(2 * M_PI * 31.7 * t + 1),
                    sin(2 * M_PI * 13.9 * t + 2) + sin(2 * M_PI * 37.1 * t + 3),
                    sin(2 * M_PI * 17.3 * t + 4) + sin(2 * M_PI * 23.9 * t + 5)} * k;
      }
    }
    return a;
  }
};
