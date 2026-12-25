// Samples are summed into 250 ms buckets. While riding, each bucket refines the
// riding posture; after an impact, each one is judged against it.
#include "crash_detector.hpp"

#include <math.h>

#include "detection_config.hpp"

namespace {

constexpr uint8_t BASELINE_MIN_BUCKETS = BASELINE_MIN_MS / BUCKET_MS;
constexpr float BASELINE_WEIGHT = static_cast<float>(BUCKET_MS) / BASELINE_TAU_MS;

struct Vec3 {
  float x;
  float y;
  float z;
};

struct Bucket {
  Vec3 sum;
  float squareSum;  // of |a|^2
  uint16_t count;
};

struct Hold {
  bool active;
  uint32_t startMs;
};

constexpr Bucket EMPTY_BUCKET = {{0.0f, 0.0f, 0.0f}, 0.0f, 0};

Bucket gBucket = EMPTY_BUCKET;
uint32_t gBucketStartMs = 0;
uint32_t gLastSampleMs = 0;

// Direction of "up" in the sensor's own axes while riding. Learning it instead of
// assuming it means the board can be mounted at any angle.
Vec3 gBaseline = {0.0f, 0.0f, 0.0f};
uint8_t gBaselineBuckets = 0;

bool gAssessing = false;
Impact gImpact = {0.0f, 0};
Hold gDownHold = {false, 0};
Hold gStillHold = {false, 0};
Vec3 gStillReference = {0.0f, 0.0f, 0.0f};
Vec3 gPosture = {0.0f, 0.0f, 0.0f};
bool gPostureKnown = false;

float dot(const Vec3 &a, const Vec3 &b) {
  return a.x * b.x + a.y * b.y + a.z * b.z;
}

float length(const Vec3 &v) {
  return sqrtf(dot(v, v));
}

// Moves `average` a fraction of the way towards `value`.
void blend(Vec3 &average, const Vec3 &value, float weight) {
  average.x += weight * (value.x - average.x);
  average.y += weight * (value.y - average.y);
  average.z += weight * (value.z - average.z);
}

bool isBetween(float value, float low, float high) {
  return value >= low && value <= high;
}

bool isTurnedFromBaseline(const Vec3 &v, float limitCos) {
  return dot(v, gBaseline) <= limitCos * length(v) * length(gBaseline);
}

void restartWindow(uint32_t nowMs) {
  gBucket = EMPTY_BUCKET;
  gBucketStartMs = nowMs;
  gDownHold.active = false;
  gStillHold.active = false;
  gPostureKnown = false;
}

// The average over a bucket cancels most road vibration. A bucket far from 1 g is
// braking, cornering or falling and says little about which way is up.
void learnBaseline(const Vec3 &mean) {
  if (!isBetween(length(mean), BASELINE_MIN_G, BASELINE_MAX_G)) {
    return;
  }

  // A plain average until there is enough history, then a slow low-pass.
  if (gBaselineBuckets < 255) {
    gBaselineBuckets++;
  }
  const float weight = 1.0f / gBaselineBuckets;
  blend(gBaseline, mean, weight > BASELINE_WEIGHT ? weight : BASELINE_WEIGHT);
}

// Tracks how long `condition` has held without a break.
bool hasHeld(Hold &hold, bool condition, uint32_t holdMs, uint32_t nowMs) {
  if (!condition) {
    hold.active = false;
    return false;
  }
  if (!hold.active) {
    if (gBucketStartMs - gImpact.timeMs > ASSESS_MS) {
      return false;
    }
    hold = {true, gBucketStartMs};
  }
  return nowMs - hold.startMs >= holdMs;
}

bool judgeBucket(const Vec3 &mean, float variance, uint32_t nowMs) {
  const bool baselineKnown = gBaselineBuckets >= BASELINE_MIN_BUCKETS;

  // Half the weight on the newest bucket rides out the jolts of a sliding rider.
  blend(gPosture, mean, gPostureKnown ? 0.5f : 1.0f);
  gPostureKnown = true;

  const bool down = baselineKnown &&
                    isBetween(length(gPosture), GRAVITY_MIN_G, GRAVITY_MAX_G) &&
                    isTurnedFromBaseline(gPosture, DOWN_ANGLE_COS);
  if (hasHeld(gDownHold, down, DOWN_HOLD_MS, nowMs)) {
    gAssessing = false;
    return true;
  }

  const bool still = variance <= STILL_RMS_G * STILL_RMS_G &&
                     isBetween(length(mean), GRAVITY_MIN_G, GRAVITY_MAX_G);
  const Vec3 drift = {mean.x - gStillReference.x, mean.y - gStillReference.y,
                      mean.z - gStillReference.z};
  if (dot(drift, drift) > STILL_DRIFT_G * STILL_DRIFT_G) {
    gStillHold.active = false;
  }
  if (!gStillHold.active) {
    gStillReference = mean;
  }
  if (hasHeld(gStillHold, still, STILL_HOLD_MS, nowMs)) {
    gAssessing = false;
    // Without a riding posture to compare with, stillness is the only evidence.
    return !baselineKnown || gImpact.peakG >= SEVERE_IMPACT_G ||
           isTurnedFromBaseline(mean, SLUMPED_ANGLE_COS);
  }

  if (!gDownHold.active && !gStillHold.active && nowMs - gImpact.timeMs >= ASSESS_MS) {
    gAssessing = false;  // the rider rode on
  }
  return false;
}

bool finishBucket(uint32_t nowMs) {
  const float scale = 1.0f / gBucket.count;
  const Vec3 mean = {gBucket.sum.x * scale, gBucket.sum.y * scale, gBucket.sum.z * scale};

  bool crashed = false;
  if (gAssessing) {
    crashed = judgeBucket(mean, gBucket.squareSum * scale - dot(mean, mean), nowMs);
  } else {
    learnBaseline(mean);
  }

  gBucket = EMPTY_BUCKET;
  gBucketStartMs = nowMs;
  return crashed;
}

}  // namespace

bool updateCrashDetector(float ax, float ay, float az, uint32_t nowMs, Impact &impact) {
  if (nowMs - gLastSampleMs > SAMPLE_GAP_MS) {
    restartWindow(nowMs);
  }
  gLastSampleMs = nowMs;

  const Vec3 sample = {ax, ay, az};
  const float square = dot(sample, sample);
  if (square >= IMPACT_G * IMPACT_G) {
    const float magnitudeG = sqrtf(square);
    if (!gAssessing || magnitudeG > gImpact.peakG) {
      gImpact.peakG = magnitudeG;
    }
    gImpact.timeMs = nowMs;
    gAssessing = true;
    restartWindow(nowMs);
    return false;
  }

  gBucket.sum.x += ax;
  gBucket.sum.y += ay;
  gBucket.sum.z += az;
  gBucket.squareSum += square;
  gBucket.count++;

  if (nowMs - gBucketStartMs < BUCKET_MS || !finishBucket(nowMs)) {
    return false;
  }
  impact = gImpact;
  return true;
}
