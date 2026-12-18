#pragma once

#include <stdint.h>
#include "types.h"
#include "config.h"
#include "logic.h"
#include "tracker.h"

struct Readings {
  bool  soilRawOk = false;  float soilRaw = 0;
  bool  soilOk = false;     float soilPct = 0;
  bool  tempOk = false;     float tempC = 0;
  bool  airOk = false;      float airHumPct = 0;
  bool  distOk = false;     float distCm = 0;
  bool  waterOk = false;    float waterPct = 0;

  // Seguidor solar (2 LDR; % do fundo de escala do ADC = luz RELATIVA, não lux)
  bool  ldrOk = false;      float ldrLeftPct = 0;  float ldrRightPct = 0;  bool ldrSaturated = false;
  // Boia da caixa da chuva (já confirmada por tempo): true = há água para bombear
  bool  rainWater = false;
};

class SensorHub {
 public:
  void begin();
  // Chamar a cada iteração do loop(). Cada sensor respeita seu próprio período.
  void update(uint32_t nowMs, const Settings& cfg);

  const Readings& readings() const { return r_; }
  SensorInputs inputs() const;
  TrackerInputs trackerInputs() const;

  // Contadores para diagnóstico no Monitor Serial.
  uint32_t dhtFailures() const { return dhtFailTotal_; }

 private:
  void updateSoil(uint32_t now);
  void updateDht(uint32_t now);
  void updateUltrasonic(uint32_t now);
  void updateLdr(uint32_t now);
  void updateRainFloat(uint32_t now);
  float pingOnceCm();

  Readings r_;

  // solo
  float    soilRing_[SOIL_FILTER_WINDOW] = {0};
  uint8_t  soilCount_ = 0, soilIdx_ = 0, soilBadStreak_ = 0;
  uint32_t soilLast_ = 0;
  uint32_t soilPoweredAt_ = 0;
  bool     soilPowered_ = false;

  // DHT
  uint32_t dhtLast_ = 0, dhtLastOk_ = 0;
  bool     dhtEverOk_ = false;
  uint8_t  dhtBadStreak_ = 0;
  uint32_t dhtFailTotal_ = 0;
  float    dhtTemp_ = 0, dhtHum_ = 0;

  // ultrassônico
  float    usRing_[ULTRASONIC_WINDOW];
  uint8_t  usIdx_ = 0;
  uint32_t usLast_ = 0;

  // LDR e boia
  uint32_t ldrLast_ = 0;
  uint32_t floatLast_ = 0;
  DebouncedFlag rainFlag_;
};
