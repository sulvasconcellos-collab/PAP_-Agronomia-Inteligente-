#pragma once

#include <stddef.h>
#include <stdint.h>
#include "types.h"
#include "logic.h"
#include "refill.h"
#include "tracker.h"

struct CommandContext {
  // entradas
  Settings*             settings = nullptr;
  IrrigationController* controller = nullptr;
  RefillController*     refill = nullptr;
  SunTracker*           tracker = nullptr;
  uint32_t              nowMs = 0;
  SensorInputs          inputs;
  bool   soilRawOk = false;  float soilRaw = 0;
  bool   distOk = false;     float distCm = 0;

  RemoteConfig* remote = nullptr;
  bool          local = false;

  // saídas (o chamador age sobre elas)
  bool settingsChanged = false;
  bool wantTelemetry = false;
  bool wantConfig = false;
  bool remoteChanged = false;
  bool wantRemote = false;
};

size_t handleCommand(const char* line, CommandContext& ctx, char* out, size_t cap);
