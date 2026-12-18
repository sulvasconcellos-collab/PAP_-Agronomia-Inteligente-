#pragma once

#include <stdint.h>
#include "types.h"

enum class RefillStop : uint8_t {
  None = 0,
  User,
  Full,
  Timeout,
  RainEmpty,
  SensorFault,
  Fault
};

enum class RefillStartError : uint8_t {
  None = 0,
  AlreadyOn,
  RainEmpty,
  ReservoirSensorFault,
  AlreadyFull,
  Fault,
  TooSoon
};

enum class RefillFault : uint8_t {
  None = 0,
  Ineffective,
  Driver
};

struct RefillEvent {
  bool       started;
  bool       manual;
  RefillStop reason;
};

const char* refillStopName(RefillStop r);
const char* refillStartErrorName(RefillStartError e);
const char* refillFaultName(RefillFault f);

class RefillController {
 public:
  void begin(const Settings* settings, uint32_t nowMs);

  void update(uint32_t nowMs, const SensorInputs& in);

  // "Reabastecer agora". durationS = 0 usa refillMaxRunS; sempre limitado a ele.
  RefillStartError requestManualStart(uint32_t nowMs, const SensorInputs& in, uint16_t durationS);

  void requestStop(uint32_t nowMs);

  // O usuário voltou a escolher o modo automático: libera o automático já.
  void clearAutoHold() { holdAuto_ = false; }

  void reportDriverFault(uint32_t nowMs);
  void clearFaults();

  bool        on() const { return on_; }
  bool        runIsManual() const { return on_ && manual_; }
  uint16_t    remainingS(uint32_t nowMs) const;
  RefillFault fault() const { return fault_; }

  // "none" | "reservoir_sensor" | "reservoir_full" | "rain_empty" | "refill_fault"
  const char* blockReason(const SensorInputs& in) const;

  bool popEvent(RefillEvent* out);

 private:
  void startRun(uint32_t nowMs, const SensorInputs& in, bool manual, uint32_t limitMs);
  void stopRun(uint32_t nowMs, const SensorInputs& in, RefillStop r);
  void pushEvent(const RefillEvent& e);

  const Settings* s_ = nullptr;

  bool      on_ = false;
  bool      manual_ = false;
  uint32_t  startMs_ = 0;
  uint32_t  limitMs_ = 0;
  float     startPct_ = 0.0f;

  bool      hasStopped_ = false;
  uint32_t  lastStopMs_ = 0;
  uint32_t  bootMs_ = 0;

  bool      wantFill_ = false;
  bool      holdAuto_ = false;
  uint32_t  holdAutoSinceMs_ = 0;

  RefillFault fault_ = RefillFault::None;
  uint8_t   ineffectiveCount_ = 0;

  RefillEvent events_[4];
  uint8_t   evHead_ = 0, evCount_ = 0;
};
