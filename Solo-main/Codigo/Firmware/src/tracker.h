#pragma once

#include <stdint.h>
#include "types.h"

struct TrackerInputs {
  bool  valid = false;
  float leftPct = 0.0f;
  float rightPct = 0.0f;
  bool  saturated = false;
};

enum class TrackerState : uint8_t {
  Manual = 0,
  Tracking,
  Aligned,
  Dark,
  Saturated,
  SensorFault,
  Limit
};

const char* trackerStateName(TrackerState s);

class SunTracker {
 public:
  void begin(const Settings* settings, uint32_t nowMs);

  void update(uint32_t nowMs, const TrackerInputs& in);

  // Ângulo-alvo do modo manual (0–180; é limitado a [min, max] dos Settings).
  void setManualAngle(int deg);

  int          angle() const { return angle_; }
  TrackerState state() const { return state_; }
  bool         haveLight() const { return have_; }
  float        leftPct() const { return sl_; }
  float        rightPct() const { return sr_; }
  float        lightPct() const { return 0.5f * (sl_ + sr_); }

 private:
  int  clampDeg(int d) const;

  const Settings* s_ = nullptr;

  bool     have_ = false;
  bool     saturated_ = false;
  float    sl_ = 0.0f, sr_ = 0.0f;
  int      angle_ = 90;
  int      manualTarget_ = 90;
  TrackerState state_ = TrackerState::Manual;
  uint32_t lastSampleMs_ = 0, lastStepMs_ = 0;
  bool     sampledOnce_ = false;
  bool     inDark_ = false;
  uint32_t darkSinceMs_ = 0;
};
