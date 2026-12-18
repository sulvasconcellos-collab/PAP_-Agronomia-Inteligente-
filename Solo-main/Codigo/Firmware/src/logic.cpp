#include "logic.h"
#include "config.h"

#include <math.h>
#include <string.h>

Settings Settings::defaults() {
  Settings s;
  s.soilRawDry    = DEFAULT_SOIL_RAW_DRY;
  s.soilRawWet    = DEFAULT_SOIL_RAW_WET;
  s.tankEmptyCm   = DEFAULT_TANK_EMPTY_CM;
  s.tankFullCm    = DEFAULT_TANK_FULL_CM;
  s.soilDryPct    = DEFAULT_SOIL_DRY_PCT;
  s.soilTargetPct = DEFAULT_SOIL_TARGET_PCT;
  s.waterLowPct   = DEFAULT_WATER_LOW_PCT;
  s.waterBlockPct = DEFAULT_WATER_BLOCK_PCT;
  s.maxRunS       = DEFAULT_MAX_RUN_S;
  s.manualRunS    = DEFAULT_MANUAL_RUN_S;
  s.cooldownS     = DEFAULT_COOLDOWN_S;
  s.automaticMode = true;
  s.refillStartPct = DEFAULT_REFILL_START_PCT;
  s.refillStopPct  = DEFAULT_REFILL_STOP_PCT;
  s.refillMaxRunS  = DEFAULT_REFILL_MAX_RUN_S;
  s.refillAuto     = true;
  s.trackerAuto        = DEFAULT_TRACKER_AUTO != 0;
  s.trackerMinDeg      = DEFAULT_TRACKER_MIN_DEG;
  s.trackerMaxDeg      = DEFAULT_TRACKER_MAX_DEG;
  s.trackerDeadbandPct = DEFAULT_TRACKER_DEADBAND_PCT;
  s.trackerInvert      = DEFAULT_TRACKER_INVERT != 0;
  return s;
}

bool Settings::validate(const char** err) const {
  const char* dummy;
  if (!err) err = &dummy;

  if (!isfinite(soilRawDry) || !isfinite(soilRawWet) ||
      !isfinite(tankEmptyCm) || !isfinite(tankFullCm)) {
    *err = "invalid_number";
    return false;
  }
  if (fabsf(soilRawDry - soilRawWet) < 200.0f) {
    *err = "soil_calibration_too_close";
    return false;
  }
  if (soilRawDry < 0 || soilRawDry > 4095 || soilRawWet < 0 || soilRawWet > 4095) {
    *err = "soil_calibration_out_of_range";
    return false;
  }
  if (tankFullCm < ULTRASONIC_MIN_CM || tankEmptyCm > ULTRASONIC_MAX_CM ||
      (tankEmptyCm - tankFullCm) < 2.0f) {
    *err = "tank_calibration_invalid";
    return false;
  }
  if (!(soilDryPct < soilTargetPct) || soilTargetPct > 100) {
    *err = "invalid_soil_thresholds";
    return false;
  }
  if (!(waterBlockPct < waterLowPct) || waterLowPct > 100) {
    *err = "invalid_water_thresholds";
    return false;
  }
  const uint32_t hardS = PUMP_HARD_LIMIT_MS / 1000UL;
  if (maxRunS < 1 || maxRunS + 10UL > hardS) {
    *err = "invalid_max_run";
    return false;
  }
  if (manualRunS < 1 || manualRunS > maxRunS) {
    *err = "invalid_manual_run";
    return false;
  }
  if (!(refillStartPct < refillStopPct) || refillStopPct > 100 ||
      (unsigned)(refillStopPct - refillStartPct) < REFILL_MIN_HYSTERESIS_PCT) {
    *err = "invalid_refill_thresholds";
    return false;
  }
  if (refillMaxRunS < 5 || refillMaxRunS + 10UL > REFILL_HARD_LIMIT_MS / 1000UL) {
    *err = "invalid_refill_run";
    return false;
  }
  // Seguidor solar
  if (trackerMaxDeg > 180 || trackerMinDeg >= trackerMaxDeg || (trackerMaxDeg - trackerMinDeg) < 10) {
    *err = "invalid_tracker_range";
    return false;
  }
  if (trackerDeadbandPct < 1 || trackerDeadbandPct > 50) {
    *err = "invalid_tracker_deadband";
    return false;
  }
  return true;
}

RemoteConfig RemoteConfig::defaults() {
  RemoteConfig c;
  memset(&c, 0, sizeof c);
  c.enabled = false;
  c.mqttPort = 8883;
  c.mqttTls = true;
  return c;
}

static bool hostnameOk(const char* h) {
  const size_t n = strlen(h);
  if (n == 0 || n > 64) return false;
  for (size_t i = 0; i < n; i++) {
    const char ch = h[i];
    const bool ok = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
                    (ch >= '0' && ch <= '9') || ch == '.' || ch == '-';
    if (!ok) return false;
  }
  return h[0] != '.' && h[0] != '-';
}

static bool deviceIdOk(const char* id) {
  if (strlen(id) != 16) return false;
  for (int i = 0; i < 16; i++) {
    const char ch = id[i];
    if (!((ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f'))) return false;
  }
  return true;
}

bool RemoteConfig::validate(const char** err) const {
  const char* dummy;
  if (!err) err = &dummy;
  // Strings sempre terminadas (proteção contra dados corrompidos na NVS).
  if (memchr(ssid, 0, sizeof ssid) == nullptr || memchr(wifiPass, 0, sizeof wifiPass) == nullptr ||
      memchr(mqttHost, 0, sizeof mqttHost) == nullptr || memchr(mqttUser, 0, sizeof mqttUser) == nullptr ||
      memchr(mqttPass, 0, sizeof mqttPass) == nullptr || memchr(deviceId, 0, sizeof deviceId) == nullptr) {
    *err = "invalid_value";
    return false;
  }
  if (deviceId[0] != '\0' && !deviceIdOk(deviceId)) { *err = "invalid_device_id"; return false; }
  if (!enabled) return true;

  if (ssid[0] == '\0') { *err = "wifi_ssid_required"; return false; }
  const size_t pl = strlen(wifiPass);
  if (pl != 0 && pl < 8) { *err = "wifi_password_too_short"; return false; }
  if (!hostnameOk(mqttHost)) { *err = "invalid_mqtt_host"; return false; }
  if (mqttPort < 1) { *err = "invalid_mqtt_port"; return false; }
  if (!deviceIdOk(deviceId)) { *err = "invalid_device_id"; return false; }
  return true;
}

bool soilRawValid(float raw) {
  return isfinite(raw) && raw >= SOIL_RAW_MIN_VALID && raw <= SOIL_RAW_MAX_VALID;
}

static float clampPct(float v) {
  if (v < 0.0f) return 0.0f;
  if (v > 100.0f) return 100.0f;
  return v;
}

float soilRawToPercent(float raw, float rawDry, float rawWet) {
  const float span = rawWet - rawDry;
  if (fabsf(span) < 1.0f) return 0.0f;
  return clampPct((raw - rawDry) / span * 100.0f);
}

float distanceToLevelPercent(float distanceCm, float emptyCm, float fullCm) {
  const float span = emptyCm - fullCm;
  if (span < 0.5f) return 0.0f;
  return clampPct((emptyCm - distanceCm) / span * 100.0f);
}

float echoToCm(uint32_t echoUs, float tempC) {
  const float t = isfinite(tempC) ? tempC : 20.0f;
  const float speedMs = 331.3f + 0.606f * t;
  const float cmPerUs = speedMs / 10000.0f;
  return (float)echoUs * cmPerUs / 2.0f;
}

float medianOf(const float* values, int n) {
  if (n <= 0) return NAN;
  if (n > 16) n = 16;
  float tmp[16];
  for (int i = 0; i < n; i++) tmp[i] = values[i];
  for (int i = 1; i < n; i++) {
    float k = tmp[i];
    int j = i - 1;
    while (j >= 0 && tmp[j] > k) { tmp[j + 1] = tmp[j]; j--; }
    tmp[j + 1] = k;
  }
  if (n & 1) return tmp[n / 2];
  return 0.5f * (tmp[n / 2 - 1] + tmp[n / 2]);
}

bool DebouncedFlag::update(uint32_t nowMs, bool raw, uint32_t trueAfterMs, uint32_t falseAfterMs) {
  if (raw == value_) {
    cand_ = value_;
    since_ = nowMs;
  } else if (raw != cand_) {
    cand_ = raw;
    since_ = nowMs;
  } else if ((uint32_t)(nowMs - since_) >= (raw ? trueAfterMs : falseAfterMs)) {
    value_ = raw;
  }
  return value_;
}

const char* stopReasonName(StopReason r) {
  switch (r) {
    case StopReason::User:               return "user";
    case StopReason::TargetReached:      return "target_reached";
    case StopReason::Timeout:            return "timeout";
    case StopReason::ReservoirEmpty:     return "reservoir_empty";
    case StopReason::WaterSensorFault:   return "reservoir_sensor_fault";
    case StopReason::SoilSensorFault:    return "soil_sensor_fault";
    case StopReason::ClientDisconnected: return "client_disconnected";
    case StopReason::PumpFault:          return "pump_fault";
    default:                             return "none";
  }
}

const char* startErrorName(StartError e) {
  switch (e) {
    case StartError::AlreadyOn:        return "already_on";
    case StartError::ReservoirEmpty:   return "reservoir_empty";
    case StartError::WaterSensorFault: return "reservoir_sensor_fault";
    case StartError::PumpFault:        return "pump_fault";
    case StartError::TooSoon:          return "too_soon";
    default:                           return "none";
  }
}

const char* faultName(FaultCode f) {
  switch (f) {
    case FaultCode::IrrigationIneffective: return "irrigation_ineffective";
    case FaultCode::PumpDriver:            return "pump_driver";
    default:                               return "none";
  }
}

void IrrigationController::begin(const Settings* settings, uint32_t nowMs) {
  s_ = settings;
  bootMs_ = nowMs;
  on_ = false;
  hasStopped_ = false;
  lockout_ = false;
  fault_ = FaultCode::None;
  havePrevStart_ = false;
  ineffectiveCount_ = 0;
  evHead_ = evCount_ = 0;
}

void IrrigationController::pushEvent(const PumpEvent& e) {
  if (evCount_ == 4) {
    evHead_ = (evHead_ + 1) & 3;
    evCount_--;
  }
  events_[(evHead_ + evCount_) & 3] = e;
  evCount_++;
}

bool IrrigationController::popEvent(PumpEvent* out) {
  if (evCount_ == 0) return false;
  *out = events_[evHead_];
  evHead_ = (evHead_ + 1) & 3;
  evCount_--;
  return true;
}

void IrrigationController::startRun(uint32_t nowMs, bool manual, uint32_t limitMs) {
  on_ = true;
  manual_ = manual;
  remoteRun_ = false;
  startMs_ = nowMs;
  limitMs_ = limitMs;
  pushEvent({true, manual, StopReason::None});
}

void IrrigationController::stopRun(uint32_t nowMs, StopReason r) {
  if (!on_) return;
  on_ = false;
  hasStopped_ = true;
  lastStopMs_ = nowMs;
  pushEvent({false, manual_, r});
}

void IrrigationController::update(uint32_t nowMs, const SensorInputs& in) {
  if (!s_) return;

  if (in.waterValid) {
    if (in.waterPct <= s_->waterBlockPct)                         lockout_ = true;
    else if (lockout_ && in.waterPct >= s_->waterLowPct)          lockout_ = false;
  }

  // 2) Bomba ligada: verificar TODAS as condições de parada.
  if (on_) {
    if (!in.waterValid)                          { stopRun(nowMs, StopReason::WaterSensorFault); return; }
    if (lockout_)                                { stopRun(nowMs, StopReason::ReservoirEmpty);   return; }
    if (fault_ != FaultCode::None)               { stopRun(nowMs, StopReason::PumpFault);        return; }
    if ((uint32_t)(nowMs - startMs_) >= limitMs_){ stopRun(nowMs, StopReason::Timeout);          return; }
    if (!manual_) {
      if (!in.soilValid)                         { stopRun(nowMs, StopReason::SoilSensorFault);  return; }
      if (in.soilPct >= s_->soilTargetPct)       { stopRun(nowMs, StopReason::TargetReached);    return; }
    }
    return;
  }

  // 3) Bomba desligada: solo já está bem -> zera o histórico de "ineficaz".
  if (in.soilValid && in.soilPct >= s_->soilDryPct) {
    havePrevStart_ = false;
    ineffectiveCount_ = 0;
  }

  // 4) Início automático — todas as condições precisam ser verdadeiras.
  if (!s_->automaticMode)                                   return;
  if ((uint32_t)(nowMs - bootMs_) < BOOT_GRACE_MS)          return;
  if (!in.soilValid || !in.waterValid)                      return;
  if (lockout_ || fault_ != FaultCode::None)                return;
  if (in.soilPct >= s_->soilDryPct)                         return;
  if (hasStopped_) {
    const uint32_t since = (uint32_t)(nowMs - lastStopMs_);
    if (since < MIN_OFF_BETWEEN_RUNS_MS)                    return;
    if (since < (uint32_t)s_->cooldownS * 1000UL)           return;
  }

  // O ciclo anterior surtiu efeito? Se 3 seguidos não surtiram, trava.
  if (havePrevStart_) {
    const float rise = in.soilPct - prevStartSoil_;
    if (rise < INEFFECTIVE_MIN_RISE_PCT) ineffectiveCount_++;
    else                                  ineffectiveCount_ = 0;
    if (ineffectiveCount_ >= INEFFECTIVE_MAX_CYCLES) {
      fault_ = FaultCode::IrrigationIneffective;
      return;
    }
  }
  prevStartSoil_ = in.soilPct;
  havePrevStart_ = true;

  startRun(nowMs, false, (uint32_t)s_->maxRunS * 1000UL);
}

StartError IrrigationController::requestManualStart(uint32_t nowMs, const SensorInputs& in,
                                                    uint16_t durationS, bool remoteOrigin) {
  if (!s_) return StartError::PumpFault;
  if (on_) return StartError::AlreadyOn;
  if (!in.waterValid) return StartError::WaterSensorFault;
  if (lockout_ || in.waterPct <= s_->waterBlockPct) return StartError::ReservoirEmpty;
  if (fault_ != FaultCode::None) return StartError::PumpFault;
  if (hasStopped_ && (uint32_t)(nowMs - lastStopMs_) < MIN_OFF_BETWEEN_RUNS_MS)
    return StartError::TooSoon;

  uint32_t d = durationS ? durationS : s_->manualRunS;
  if (d < 1) d = 1;
  if (d > s_->maxRunS) d = s_->maxRunS;
  startRun(nowMs, true, d * 1000UL);
  remoteRun_ = remoteOrigin;
  return StartError::None;
}

void IrrigationController::requestStop(uint32_t nowMs) {
  stopRun(nowMs, StopReason::User);
}

void IrrigationController::onClientDisconnected(uint32_t nowMs) {
  if (on_ && manual_ && !remoteRun_) stopRun(nowMs, StopReason::ClientDisconnected);
}

void IrrigationController::reportPumpDriverFault(uint32_t nowMs) {
  fault_ = FaultCode::PumpDriver;
  stopRun(nowMs, StopReason::PumpFault);
}

void IrrigationController::clearFaults() {
  fault_ = FaultCode::None;
  havePrevStart_ = false;
  ineffectiveCount_ = 0;
}

uint16_t IrrigationController::remainingS(uint32_t nowMs) const {
  if (!on_) return 0;
  const uint32_t el = (uint32_t)(nowMs - startMs_);
  if (el >= limitMs_) return 0;
  return (uint16_t)((limitMs_ - el + 999UL) / 1000UL);
}

uint16_t IrrigationController::cooldownRemainingS(uint32_t nowMs) const {
  if (!s_ || on_ || !hasStopped_) return 0;
  const uint32_t since = (uint32_t)(nowMs - lastStopMs_);
  const uint32_t cd = (uint32_t)s_->cooldownS * 1000UL;
  if (since >= cd) return 0;
  return (uint16_t)((cd - since + 999UL) / 1000UL);
}

const char* IrrigationController::blockReason(const SensorInputs& in) const {
  if (!in.waterValid)                  return "reservoir_sensor";
  if (lockout_ || (s_ && in.waterPct <= s_->waterBlockPct)) return "reservoir_empty";
  if (fault_ != FaultCode::None)       return "pump_fault";
  return "none";
}
