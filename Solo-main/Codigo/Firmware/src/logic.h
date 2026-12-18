#pragma once

#include <stdint.h>
#include "types.h"

// Leitura ADC bruta plausível? (fora da faixa = fio solto / curto / sem energia)
bool  soilRawValid(float raw);

float soilRawToPercent(float raw, float rawDry, float rawWet);

// Distância medida (cm) -> % de água no reservatório (0–100).
float distanceToLevelPercent(float distanceCm, float emptyCm, float fullCm);

float echoToCm(uint32_t echoUs, float tempC);

// Mediana de `n` valores (n <= 16). Não altera o vetor de entrada.
float medianOf(const float* values, int n);

class DebouncedFlag {
 public:
  void begin(bool initial, uint32_t nowMs) { value_ = cand_ = initial; since_ = nowMs; }
  // `trueAfterMs`: tempo estável em true para virar true; `falseAfterMs`: idem para false.
  bool update(uint32_t nowMs, bool raw, uint32_t trueAfterMs, uint32_t falseAfterMs);
  bool value() const { return value_; }

 private:
  bool     value_ = false;
  bool     cand_ = false;
  uint32_t since_ = 0;
};

enum class StopReason : uint8_t {
  None = 0,
  User,
  TargetReached,
  Timeout,
  ReservoirEmpty,
  WaterSensorFault,
  SoilSensorFault,
  ClientDisconnected,
  PumpFault
};

enum class StartError : uint8_t {
  None = 0,
  AlreadyOn,
  ReservoirEmpty,
  WaterSensorFault,
  PumpFault,
  TooSoon
};

enum class FaultCode : uint8_t {
  None = 0,
  IrrigationIneffective,
  PumpDriver
};

struct PumpEvent {
  bool       started;
  bool       manual;
  StopReason reason;
};

const char* stopReasonName(StopReason r);
const char* startErrorName(StartError e);
const char* faultName(FaultCode f);

class IrrigationController {
 public:
  void begin(const Settings* settings, uint32_t nowMs);

  void update(uint32_t nowMs, const SensorInputs& in);

  StartError requestManualStart(uint32_t nowMs, const SensorInputs& in, uint16_t durationS,
                                bool remoteOrigin = false);

  void requestStop(uint32_t nowMs);
  void onClientDisconnected(uint32_t nowMs);
  void reportPumpDriverFault(uint32_t nowMs);
  void clearFaults();

  bool      pumpOn() const { return on_; }
  bool      runIsManual() const { return on_ && manual_; }
  uint16_t  remainingS(uint32_t nowMs) const;
  uint16_t  cooldownRemainingS(uint32_t nowMs) const;
  FaultCode fault() const { return fault_; }
  bool      tankLockout() const { return lockout_; }

  // "none" | "reservoir_sensor" | "reservoir_empty" | "pump_fault"
  const char* blockReason(const SensorInputs& in) const;

  bool popEvent(PumpEvent* out);

 private:
  void startRun(uint32_t nowMs, bool manual, uint32_t limitMs);
  void stopRun(uint32_t nowMs, StopReason r);
  void pushEvent(const PumpEvent& e);

  const Settings* s_ = nullptr;

  bool      on_ = false;
  bool      manual_ = false;
  bool      remoteRun_ = false;
  uint32_t  startMs_ = 0;
  uint32_t  limitMs_ = 0;

  bool      hasStopped_ = false;
  uint32_t  lastStopMs_ = 0;
  uint32_t  bootMs_ = 0;

  bool      lockout_ = false;
  FaultCode fault_ = FaultCode::None;

  // Detecção de "irrigação ineficaz"
  bool      havePrevStart_ = false;
  float     prevStartSoil_ = 0.0f;
  uint8_t   ineffectiveCount_ = 0;

  PumpEvent events_[4];
  uint8_t   evHead_ = 0, evCount_ = 0;
};
