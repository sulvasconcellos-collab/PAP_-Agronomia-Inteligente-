#include "tracker.h"
#include "config.h"

#include <math.h>

const char* trackerStateName(TrackerState s) {
  switch (s) {
    case TrackerState::Manual:      return "manual";
    case TrackerState::Tracking:    return "tracking";
    case TrackerState::Aligned:     return "aligned";
    case TrackerState::Dark:        return "dark";
    case TrackerState::Saturated:   return "saturated";
    case TrackerState::SensorFault: return "sensor_fault";
    case TrackerState::Limit:       return "limit";
    default:                        return "manual";
  }
}

int SunTracker::clampDeg(int d) const {
  const int lo = s_ ? (int)s_->trackerMinDeg : 0;
  const int hi = s_ ? (int)s_->trackerMaxDeg : 180;
  if (d < lo) return lo;
  if (d > hi) return hi;
  return d;
}

void SunTracker::begin(const Settings* settings, uint32_t nowMs) {
  s_ = settings;
  have_ = false;
  saturated_ = false;
  inDark_ = false;
  sl_ = sr_ = 0.0f;
  sampledOnce_ = false;
  lastSampleMs_ = lastStepMs_ = nowMs;
  angle_ = clampDeg(TRACKER_HOME_DEG);
  manualTarget_ = angle_;
  state_ = s_ && s_->trackerAuto ? TrackerState::SensorFault : TrackerState::Manual;
}

void SunTracker::setManualAngle(int deg) {
  if (deg < 0) deg = 0;
  if (deg > 180) deg = 180;
  manualTarget_ = clampDeg(deg);
}

void SunTracker::update(uint32_t nowMs, const TrackerInputs& in) {
  if (!s_) return;

  // 1) Filtro exponencial: uma amostra a cada LDR_SAMPLE_PERIOD_MS (independe da taxa do loop).
  if ((uint32_t)(nowMs - lastSampleMs_) >= LDR_SAMPLE_PERIOD_MS || !sampledOnce_) {
    lastSampleMs_ = nowMs;
    sampledOnce_ = true;
    if (!in.valid) {
      have_ = false;
    } else {
      if (!have_) { sl_ = in.leftPct; sr_ = in.rightPct; have_ = true; }
      else {
        sl_ += TRACKER_SMOOTH_ALPHA * (in.leftPct  - sl_);
        sr_ += TRACKER_SMOOTH_ALPHA * (in.rightPct - sr_);
      }
      saturated_ = in.saturated;
    }
  }

  // 2) Um passo a cada TRACKER_STEP_PERIOD_MS.
  if ((uint32_t)(nowMs - lastStepMs_) < TRACKER_STEP_PERIOD_MS) return;
  lastStepMs_ = nowMs;

  // Mantém o ângulo atual dentro dos limites mesmo se o usuário os estreitar.
  angle_ = clampDeg(angle_);

  if (!s_->trackerAuto) {
    state_ = TrackerState::Manual;
    const int target = clampDeg(manualTarget_);
    if (angle_ < target)      angle_ = (target - angle_ > TRACKER_MANUAL_STEP_DEG) ? angle_ + TRACKER_MANUAL_STEP_DEG : target;
    else if (angle_ > target) angle_ = (angle_ - target > TRACKER_MANUAL_STEP_DEG) ? angle_ - TRACKER_MANUAL_STEP_DEG : target;
    return;
  }

  manualTarget_ = angle_;

  // ---- automático
  if (!have_)                      { inDark_ = false; state_ = TrackerState::SensorFault; return; }
  if (saturated_)                  { inDark_ = false; state_ = TrackerState::Saturated;   return; }
  const float total = sl_ + sr_;
  if (0.5f * total < TRACKER_DARK_PCT) {
    state_ = TrackerState::Dark;
    if (!inDark_) { inDark_ = true; darkSinceMs_ = nowMs; }
    if ((uint32_t)(nowMs - darkSinceMs_) >= TRACKER_DARK_RETURN_MS) {
      const int home = clampDeg(TRACKER_HOME_DEG);
      if (angle_ < home)      angle_ = (home - angle_ > TRACKER_MANUAL_STEP_DEG) ? angle_ + TRACKER_MANUAL_STEP_DEG : home;
      else if (angle_ > home) angle_ = (angle_ - home > TRACKER_MANUAL_STEP_DEG) ? angle_ - TRACKER_MANUAL_STEP_DEG : home;
    }
    return;
  }
  inDark_ = false;

  const float diffPct = (sl_ - sr_) / total * 100.0f;
  const float mag = fabsf(diffPct);
  if (mag <= (float)s_->trackerDeadbandPct) { state_ = TrackerState::Aligned; return; }

  const int step = (mag >= TRACKER_FAST_DIFF_PCT) ? TRACKER_FAST_STEP_DEG : TRACKER_STEP_DEG;
  // Esquerdo mais claro (diff > 0) => diminui o ângulo; "inverter" troca o sentido.
  int dir = diffPct > 0.0f ? -1 : +1;
  if (s_->trackerInvert) dir = -dir;

  const int next = clampDeg(angle_ + dir * step);
  if (next == angle_) { state_ = TrackerState::Limit; return; }
  angle_ = next;
  state_ = TrackerState::Tracking;
}
