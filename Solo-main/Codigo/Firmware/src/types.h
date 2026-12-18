#pragma once

#include <stdint.h>

// Configuração persistida na NVS e editável pelo aplicativo.
struct Settings {
  // Calibração do sensor de solo (valores ADC brutos, 0–4095)
  float soilRawDry;
  float soilRawWet;

  // Calibração do reservatório (distância sensor -> água, em cm)
  float tankEmptyCm;
  float tankFullCm;

  // Limites de irrigação (%)
  uint8_t soilDryPct;
  uint8_t soilTargetPct;
  uint8_t waterLowPct;
  uint8_t waterBlockPct;

  // Tempos
  uint16_t maxRunS;
  uint16_t manualRunS;
  uint16_t cooldownS;

  bool automaticMode;

  // Reabastecimento do reservatório com água da chuva (bomba 2)
  uint8_t  refillStartPct;
  uint8_t  refillStopPct;
  uint16_t refillMaxRunS;
  bool     refillAuto;

  // Seguidor solar (servo + 2 LDR)
  bool     trackerAuto;
  uint8_t  trackerMinDeg;
  uint8_t  trackerMaxDeg;
  uint8_t  trackerDeadbandPct;
  bool     trackerInvert;

  static Settings defaults();

  bool validate(const char** err) const;
};

// Leituras já convertidas e validadas, entregues ao controlador.
struct SensorInputs {
  bool  soilValid  = false;
  float soilPct    = 0.0f;
  bool  waterValid = false;
  float waterPct   = 0.0f;
  bool  rainHasWater = false;
};

struct RemoteConfig {
  bool     enabled;
  char     ssid[33];
  char     wifiPass[64];
  char     mqttHost[65];
  uint16_t mqttPort;
  bool     mqttTls;
  char     mqttUser[33];
  char     mqttPass[65];
  char     deviceId[17];

  static RemoteConfig defaults();
  // true se os valores são coerentes; `*err` recebe um código curto.
  bool validate(const char** err) const;
};

// Estado de runtime (não persistido).
struct RemoteStatus {
  bool wifiConnected = false;
  int  rssi = 0;
  char ip[16] = {0};
  bool mqttConnected = false;
};
