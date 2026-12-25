// Samples are summed into 250 ms buckets. While riding, each bucket refines the
// riding posture; after an impact, each one is judged against it.
#include "crash_detector.hpp"

#include <math.h>

#include "detection_config.hpp"

namespace {

constexpr uint8_t BASELINE_MIN_BUCKETS = BASELINE_MIN_MS / BUCKET_MS;
constexpr float BASELINE_WEIGHT = static_cast<float>(BUCKET_MS) / BASELINE_TAU_MS;
constexpr uint8_t HISTORY_SIZE = BASELINE_AGE_MS / BUCKET_MS;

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

// Average direction of "up" in the sensor's own axes while riding. Learning it instead
// of assuming it means the board can be mounted at any angle.
Vec3 gRiding = {0.0f, 0.0f, 0.0f};
uint8_t gRidingBuckets = 0;
Vec3 gHistory[HISTORY_SIZE];  // earlier values of gRiding, a ring
uint8_t gHistoryCount = 0;
uint8_t gHistoryNext = 0;

bool gAssessing = false;
Vec3 gBaseline = {0.0f, 0.0f, 0.0f};  // the riding posture this assessment compares with
Impact gImpact = {0.0f, 0};
uint32_t gOpenedMs = 0;
uint32_t gWindowStartMs = 0;  // last impact, or later if the sensor was away since
bool gSevere = false;
uint32_t gSevereMs = 0;
bool gWasStill = false;
bool gBackFromGap = false;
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

bool isTurned(const Vec3 &v, const Vec3 &from, float limitCos) {
  return dot(v, from) <= limitCos * length(v) * length(from);
}

bool isRidingPostureKnown() {
  return gHistoryCount > 0;
}

const Vec3 &oldestRidingPosture() {
  return gHistory[gHistoryCount < HISTORY_SIZE ? 0 : gHistoryNext];
}

void startBucket(uint32_t nowMs) {
  gBucket = EMPTY_BUCKET;
  gBucketStartMs = nowMs;
}

void clearDownHold() {
  gDownHold.active = false;
  gPostureKnown = false;
}

// The average over a bucket cancels most road vibration. A bucket far from 1 g is
// braking, cornering or falling and says little about which way is up.
void learnBaseline(const Vec3 &mean) {
  if (!isBetween(length(mean), BASELINE_MIN_G, BASELINE_MAX_G)) {
    return;
  }

  // A plain average until there is enough history, then a slow low-pass.
  if (gRidingBuckets < 255) {
    gRidingBuckets++;
  }
  const float weight = 1.0f / gRidingBuckets;
  blend(gRiding, mean, weight > BASELINE_WEIGHT ? weight : BASELINE_WEIGHT);

  if (gRidingBuckets >= BASELINE_MIN_BUCKETS) {
    gHistory[gHistoryNext] = gRiding;
    gHistoryNext = (gHistoryNext + 1) % HISTORY_SIZE;
    if (gHistoryCount < HISTORY_SIZE) {
      gHistoryCount++;
    }
  }
}

void openAssessment(uint32_t nowMs) {
  gAssessing = true;
  gOpenedMs = nowMs;
  gWindowStartMs = nowMs;
  gImpact = {0.0f, nowMs};
  gSevere = false;
  gWasStill = false;
  if (isRidingPostureKnown()) {
    gBaseline = oldestRidingPosture();
  }
}

void recordImpact(float magnitudeG, uint32_t nowMs) {
  if (!gAssessing) {
    openAssessment(nowMs);
  }
  // Bumps can keep one assessment open for minutes.
  if (gSevere && nowMs - gSevereMs > STILL_AGAIN_MS) {
    gSevere = false;
    gImpact.peakG = 0.0f;
  }
  if (magnitudeG >= SEVERE_IMPACT_G) {
    gSevere = true;
    gSevereMs = nowMs;
  }
  if (magnitudeG > gImpact.peakG) {
    gImpact.peakG = magnitudeG;
  }
  gImpact.timeMs = nowMs;
  gWindowStartMs = nowMs;
  gWasStill = false;

  startBucket(nowMs);
  gStillHold.active = false;
  // Starting over on every jolt would put the alarm off for as long as they go on.
  if (nowMs - gOpenedMs < ASSESS_MS) {
    clearDownHold();
  }
}

void resumeAfterGap(uint32_t gapMs, uint32_t nowMs) {
  startBucket(nowMs);
  gBackFromGap = true;
  if (gapMs > HOLD_GAP_MS) {
    clearDownHold();
    gStillHold.active = false;
    gWindowStartMs = nowMs;
  }
}

// Tracks how long `condition` has held without a break. A new hold may begin up to
// `beginMs` into the window.
bool hasHeld(Hold &hold, bool condition, uint32_t beginMs, uint32_t holdMs, uint32_t nowMs) {
  if (!condition) {
    hold.active = false;
    return false;
  }
  if (!hold.active) {
    if (gBucketStartMs - gWindowStartMs > beginMs) {
      return false;
    }
    hold = {true, gBucketStartMs};
  }
  return nowMs - hold.startMs >= holdMs;
}

bool judgeBucket(const Vec3 &mean, float variance, uint32_t nowMs) {
  // Half the weight on the newest bucket rides out the jolts of a sliding rider.
  blend(gPosture, mean, gPostureKnown ? 0.5f : 1.0f);
  gPostureKnown = true;

  const bool down = isRidingPostureKnown() &&
                    isBetween(length(gPosture), GRAVITY_MIN_G, GRAVITY_MAX_G) &&
                    isTurned(gPosture, gBaseline, DOWN_ANGLE_COS);
  if (hasHeld(gDownHold, down, ASSESS_MS, DOWN_HOLD_MS, nowMs)) {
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
  if (hasHeld(gStillHold, still, gWasStill ? STILL_AGAIN_MS : ASSESS_MS, STILL_HOLD_MS, nowMs)) {
    gAssessing = false;
    // Without a riding posture to compare with, stillness is the only evidence.
    return !isRidingPostureKnown() ||
           (gSevere && gStillHold.startMs - gSevereMs <= STILL_AGAIN_MS) ||
           isTurned(mean, gBaseline, SLUMPED_ANGLE_COS);
  }
  gWasStill = gWasStill || gStillHold.active;

  if (!gDownHold.active && !gStillHold.active &&
      nowMs - gWindowStartMs >= (gWasStill ? STILL_AGAIN_MS : ASSESS_MS)) {
    gAssessing = false;  // the rider rode on
  }
  return false;
}

bool finishBucket(uint32_t nowMs) {
  const float scale = 1.0f / gBucket.count;
  const Vec3 mean = {gBucket.sum.x * scale, gBucket.sum.y * scale, gBucket.sum.z * scale};

  // Whatever turned the rider over while the sensor was away went unseen.
  if (gBackFromGap && isBetween(length(mean), GRAVITY_MIN_G, GRAVITY_MAX_G)) {
    gBackFromGap = false;
    if (!gAssessing && isRidingPostureKnown() &&
        isTurned(mean, oldestRidingPosture(), DOWN_ANGLE_COS)) {
      openAssessment(gBucketStartMs);
      gImpact.peakG = length(mean);
    }
  }

  bool crashed = false;
  if (gAssessing) {
    crashed = judgeBucket(mean, gBucket.squareSum * scale - dot(mean, mean), nowMs);
  } else {
    learnBaseline(mean);
  }

  startBucket(nowMs);
  return crashed;
}

}  // namespace

bool updateCrashDetector(float ax, float ay, float az, uint32_t nowMs, Impact &impact) {
  const uint32_t gapMs = nowMs - gLastSampleMs;
  if (gapMs > SAMPLE_GAP_MS) {
    resumeAfterGap(gapMs, nowMs);
  }
  gLastSampleMs = nowMs;

  const Vec3 sample = {ax, ay, az};
  const float square = dot(sample, sample);
  if (square >= IMPACT_G * IMPACT_G) {
    recordImpact(sqrtf(square), nowMs);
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
