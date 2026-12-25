// Decides whether an impact was a crash. A pothole can hit as hard as a fall, so
// the impact alone proves nothing: what separates them is whether the rider ends
// up lying down or motionless afterwards.
//
// Plain C++ with no Arduino dependency. Acceleration is in g, time in millis().
#pragma once

#include <stdint.h>

struct Impact {
  float peakG;      // largest |a| of the episode; the +/-16 g range clips a hard crash
  uint32_t timeMs;  // last sample at or above IMPACT_G
  // If the sensor was away during the crash: the |a| and the time when it came back.
};

// Feeds one sample. Returns true once per crash and fills `impact`.
bool updateCrashDetector(float ax, float ay, float az, uint32_t nowMs, Impact &impact);
