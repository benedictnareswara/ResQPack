// Crash detection thresholds, kept free of Arduino.h so the detector can be
// built and tested on a PC. They are provisional: taken from published fall and
// motorcycle measurements, not from crashes recorded with this vest.
#pragma once

#include <stdint.h>

// An impact only opens an assessment. Speed bumps reach about 5 g and a low-side
// fall may stay under 3 g, so no threshold separates them; what follows has to.
inline constexpr float IMPACT_G = 2.5f;

// From here on, staying motionless is enough at any angle. Running alone can reach
// this level, so it never counts without the stillness.
inline constexpr float SEVERE_IMPACT_G = 8.0f;

// Turn away from the riding posture, as cosines so that the AVR needs no acos().
inline constexpr float DOWN_ANGLE_COS = 0.5f;        // 60 degrees
inline constexpr float SLUMPED_ANGLE_COS = 0.866f;   // 30 degrees

inline constexpr uint32_t DOWN_HOLD_MS = 2000;
inline constexpr uint32_t STILL_HOLD_MS = 10000;

// A hold has to begin this soon after the last impact, or the rider rode on.
inline constexpr uint32_t ASSESS_MS = 10000;

// Samples are judged in averages over this long.
inline constexpr uint32_t BUCKET_MS = 250;

// A longer gap between samples breaks a hold: nobody saw what happened meanwhile.
inline constexpr uint32_t SAMPLE_GAP_MS = 100;

// Averaged acceleration of a body that is supported, not falling or braking. The
// margin also covers the zero-g offset of the MPU6050.
inline constexpr float GRAVITY_MIN_G = 0.8f;
inline constexpr float GRAVITY_MAX_G = 1.2f;

// Motionless: RMS variation within a bucket, and drift of the average since the hold
// began (0.09 g is about 5 degrees). Breathing should pass, a rider sitting on an
// idling bike should not.
inline constexpr float STILL_RMS_G = 0.04f;
inline constexpr float STILL_DRIFT_G = 0.09f;

// Riding posture: time constant of the average, how much of it is needed before it
// is trusted, and which buckets are close enough to 1 g to say where "up" is.
inline constexpr uint32_t BASELINE_TAU_MS = 5000;
inline constexpr uint32_t BASELINE_MIN_MS = 2000;
inline constexpr float BASELINE_MIN_G = 0.85f;
inline constexpr float BASELINE_MAX_G = 1.15f;
