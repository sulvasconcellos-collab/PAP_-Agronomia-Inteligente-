#pragma once

#include <stddef.h>
#include <stdint.h>
#include "types.h"

struct TelemetryData {
  uint32_t seq = 0;
  uint32_t uptimeS = 0;

  bool  soilValid = false;   float soilPct = 0;   float soilRaw = 0;
  bool  tempValid = false;   float tempC = 0;
  bool  airValid = false;    float airHumPct = 0;
  bool  waterValid = false;  float waterPct = 0;  bool distValid = false; float waterDistCm = 0;

  bool  pumpOn = false;
  bool  pumpManual = false;
  uint16_t pumpRemainingS = 0;
  uint16_t cooldownRemainingS = 0;
  bool  automaticMode = true;

  const char* pumpBlock = "none";
  const char* fault = "none";

  // Reabastecimento com água da chuva (bomba 2)
  bool  refillOn = false;
  bool  refillManual = false;
  uint16_t refillRemainingS = 0;
  bool  refillAuto = true;
  bool  rainWater = false;
  const char* refillBlock = "none";
  const char* refillFault = "none";

  // Seguidor solar (luz RELATIVA em %, não lux; temperatura = a do DHT22, campo "temperature")
  bool  sunValid = false;
  int   sunAngle = 90;
  float sunLightPct = 0, sunLeftPct = 0, sunRightPct = 0;
  bool  trackerAuto = true;
  const char* sunState = "manual";
};

// Todas retornam o nº de bytes escritos (incluindo o '\n' final) ou 0 se não coube.
size_t buildTelemetry(char* out, size_t cap, const TelemetryData& t);
size_t buildConfig(char* out, size_t cap, const Settings& s);
size_t buildAck(char* out, size_t cap, bool hasId, int32_t id, const char* command,
                bool ok, const char* error);
size_t buildEvent(char* out, size_t cap, const char* event, bool manual, const char* reason);

size_t buildRemoteInfo(char* out, size_t cap, const RemoteConfig& c, const RemoteStatus& st);
