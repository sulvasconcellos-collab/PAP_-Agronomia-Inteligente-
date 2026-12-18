#include "refill.h"
#include "config.h"

#define REFILL_AUTO_HOLD_AFTER_USER_STOP_MS (5UL * 60UL * 1000UL)

const char* refillStopName(RefillStop r) {
  switch (r) {
    case RefillStop::User:        return "user";
    case RefillStop::Full:        return "full";
    case RefillStop::Timeout:     return "timeout";
    case RefillStop::RainEmpty:   return "rain_empty";
    case RefillStop::SensorFault: return "reservoir_sensor_fault";
    case RefillStop::Fault:       return "refill_fault";
    default:                      return "none";
  }
}

const char* refillStartErrorName(RefillStartError e) {
  switch (e) {
    case RefillStartError::AlreadyOn:            return "already_on";
    case RefillStartError::RainEmpty:            return "rain_empty";
    case RefillStartError::ReservoirSensorFault: return "reservoir_sensor_fault";
    case RefillStartError::AlreadyFull:          return "already_full";
    case RefillStartError::Fault:                return "refill_fault";
    case RefillStartError::TooSoon:              return "too_soon";
    default:                                     return "none";
  }
}

const char* refillFaultName(RefillFault f) {
  switch (f) {
    case RefillFault::Ineffective: return "refill_ineffective";
    case RefillFault::Driver:      return "refill_driver";
    default:                       return "none";
  }
}

void RefillController::begin(const Settings* settings, uint32_t nowMs) {
  s_ = settings;
  bootMs_ = nowMs;
  on_ = false;
  hasStopped_ = false;
  wantFill_ = false;
  holdAuto_ = false;
  fault_ = RefillFault::None;
  ineffectiveCount_ = 0;
  evHead_ = evCount_ = 0;
}

void RefillController::pushEvent(const RefillEvent& e) {
  if (evCount_ == 4) {
    evHead_ = (evHead_ + 1) & 3;
    evCount_--;
  }
  events_[(evHead_ + evCount_) & 3] = e;
  evCount_++;
}

bool RefillController::popEvent(RefillEvent* out) {
  if (evCount_ == 0) return false;
  *out = events_[evHead_];
  evHead_ = (evHead_ + 1) & 3;
  evCount_--;
  return true;
}

void RefillController::startRun(uint32_t nowMs, const SensorInputs& in, bool manual, uint32_t limitMs) {
  on_ = true;
  manual_ = manual;
  startMs_ = nowMs;
  limitMs_ = limitMs;
  startPct_ = in.waterPct;
  pushEvent({true, manual, RefillStop::None});
}

void RefillController::stopRun(uint32_t nowMs, const SensorInputs& in, RefillStop r) {
  if (!on_) return;
  on_ = false;
  hasStopped_ = true;
  lastStopMs_ = nowMs;
  pushEvent({false, manual_, r});

  if (r == RefillStop::Full) {
    ineffectiveCount_ = 0;
  } else if (r == RefillStop::Timeout) {
    const float rise = in.waterValid ? (in.waterPct - startPct_) : 0.0f;
    if (rise < REFILL_INEFFECTIVE_MIN_RISE_PCT) ineffectiveCount_++;
    else                                        ineffectiveCount_ = 0;
    if (ineffectiveCount_ >= REFILL_INEFFECTIVE_MAX_CYCLES) fault_ = RefillFault::Ineffective;
  }
  if (r == RefillStop::User && !manual_) {
    holdAuto_ = true;
    holdAutoSinceMs_ = nowMs;
  }
}

void RefillController::update(uint32_t nowMs, const SensorInputs& in) {
  if (!s_) return;

  // "Precisa encher": liga em <= start e só solta em >= stop (histerese).
  if (in.waterValid) {
    if (in.waterPct <= s_->refillStartPct)      wantFill_ = true;
    else if (in.waterPct >= s_->refillStopPct)  wantFill_ = false;
  }

  if (holdAuto_ && (uint32_t)(nowMs - holdAutoSinceMs_) >= REFILL_AUTO_HOLD_AFTER_USER_STOP_MS)
    holdAuto_ = false;

  // Bomba ligada: confere TODAS as condições de parada (ordem = prioridade do motivo).
  if (on_) {
    if (!in.waterValid)                                  { stopRun(nowMs, in, RefillStop::SensorFault); return; }
    if (fault_ != RefillFault::None)                     { stopRun(nowMs, in, RefillStop::Fault);       return; }
    if (in.waterPct >= s_->refillStopPct)                { stopRun(nowMs, in, RefillStop::Full);        return; }
    if (!in.rainHasWater)                                { stopRun(nowMs, in, RefillStop::RainEmpty);   return; }
    if ((uint32_t)(nowMs - startMs_) >= limitMs_)        { stopRun(nowMs, in, RefillStop::Timeout);     return; }
    return;
  }

  // Início automático — todas as condições precisam ser verdadeiras.
  if (!s_->refillAuto)                                   return;
  if (holdAuto_)                                         return;
  if ((uint32_t)(nowMs - bootMs_) < BOOT_GRACE_MS)       return;
  if (!in.waterValid || !in.rainHasWater)                return;
  if (fault_ != RefillFault::None)                       return;
  if (!wantFill_)                                        return;
  if (in.waterPct >= s_->refillStopPct)                  return;
  if (hasStopped_ && (uint32_t)(nowMs - lastStopMs_) < MIN_OFF_BETWEEN_REFILLS_MS) return;

  startRun(nowMs, in, false, (uint32_t)s_->refillMaxRunS * 1000UL);
}

RefillStartError RefillController::requestManualStart(uint32_t nowMs, const SensorInputs& in,
                                                      uint16_t durationS) {
  if (!s_) return RefillStartError::Fault;
  if (on_) return RefillStartError::AlreadyOn;
  if (!in.waterValid) return RefillStartError::ReservoirSensorFault;
  if (fault_ != RefillFault::None) return RefillStartError::Fault;
  if (in.waterPct >= s_->refillStopPct) return RefillStartError::AlreadyFull;
  if (!in.rainHasWater) return RefillStartError::RainEmpty;
  if (hasStopped_ && (uint32_t)(nowMs - lastStopMs_) < MIN_OFF_BETWEEN_REFILLS_MS)
    return RefillStartError::TooSoon;

  uint32_t d = durationS ? durationS : s_->refillMaxRunS;
  if (d < 1) d = 1;
  if (d > s_->refillMaxRunS) d = s_->refillMaxRunS;
  startRun(nowMs, in, true, d * 1000UL);
  return RefillStartError::None;
}

void RefillController::requestStop(uint32_t nowMs) {
  // Sem leitura nova aqui: a decisão de parada por "usuário" não depende do nível.
  SensorInputs none;
  none.waterPct = startPct_;
  stopRun(nowMs, none, RefillStop::User);
}

void RefillController::reportDriverFault(uint32_t nowMs) {
  fault_ = RefillFault::Driver;
  SensorInputs none;
  none.waterPct = startPct_;
  stopRun(nowMs, none, RefillStop::Fault);
}

void RefillController::clearFaults() {
  fault_ = RefillFault::None;
  ineffectiveCount_ = 0;
}

uint16_t RefillController::remainingS(uint32_t nowMs) const {
  if (!on_) return 0;
  const uint32_t el = (uint32_t)(nowMs - startMs_);
  if (el >= limitMs_) return 0;
  return (uint16_t)((limitMs_ - el + 999UL) / 1000UL);
}

const char* RefillController::blockReason(const SensorInputs& in) const {
  if (fault_ != RefillFault::None)                  return "refill_fault";
  if (!in.waterValid)                               return "reservoir_sensor";
  if (s_ && in.waterPct >= s_->refillStopPct)       return "reservoir_full";
  if (!in.rainHasWater)                             return "rain_empty";
  return "none";
}
