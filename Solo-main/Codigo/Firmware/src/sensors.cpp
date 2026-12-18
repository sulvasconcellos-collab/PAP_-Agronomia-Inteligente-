#include "sensors.h"
#include "logic.h"

#include <Arduino.h>
#include <DHT.h>
#include <math.h>

static DHT dht(PIN_DHT, DHT22);

void SensorHub::begin() {
  // ADC1 (GPIO34): faixa completa ~0–3,3 V, 12 bits.
  analogReadResolution(12);
  analogSetPinAttenuation(PIN_SOLO_ADC, ADC_11db);
  pinMode(PIN_SOLO_ADC, INPUT);

  // Sonda do solo desligada por padrão (só é energizada durante a leitura).
  digitalWrite(PIN_SOLO_POWER, LOW);
  pinMode(PIN_SOLO_POWER, OUTPUT);

  dht.begin();

  digitalWrite(PIN_US_TRIG, LOW);
  pinMode(PIN_US_TRIG, OUTPUT);
  pinMode(PIN_US_ECHO, INPUT);
  for (uint8_t i = 0; i < ULTRASONIC_WINDOW; i++) usRing_[i] = NAN;

  // Seguidor solar: LDR em ADC1 (funciona com o Wi-Fi ligado).
  analogSetPinAttenuation(PIN_LDR_LEFT, ADC_11db);
  analogSetPinAttenuation(PIN_LDR_RIGHT, ADC_11db);
  pinMode(PIN_LDR_LEFT, INPUT);
  pinMode(PIN_LDR_RIGHT, INPUT);

  // Boia da caixa da chuva. Começa em "sem água" e só vira "com água" depois de confirmada.
  pinMode(PIN_RAIN_FLOAT, RAIN_FLOAT_ACTIVE_LOW ? INPUT_PULLUP : INPUT_PULLDOWN);
  rainFlag_.begin(false, millis());
}

SensorInputs SensorHub::inputs() const {
  SensorInputs in;
  in.soilValid  = r_.soilOk;   in.soilPct  = r_.soilPct;
  in.waterValid = r_.waterOk;  in.waterPct = r_.waterPct;
  in.rainHasWater = r_.rainWater;
  return in;
}

TrackerInputs SensorHub::trackerInputs() const {
  TrackerInputs t;
  t.valid = r_.ldrOk;
  t.leftPct = r_.ldrLeftPct;
  t.rightPct = r_.ldrRightPct;
  t.saturated = r_.ldrSaturated;
  return t;
}

void SensorHub::update(uint32_t now, const Settings& cfg) {
  updateSoil(now);
  updateDht(now);
  updateUltrasonic(now);
  updateLdr(now);
  updateRainFloat(now);

  r_.soilPct  = r_.soilRawOk ? soilRawToPercent(r_.soilRaw, cfg.soilRawDry, cfg.soilRawWet) : 0;
  r_.soilOk   = r_.soilRawOk;
  r_.waterPct = r_.distOk ? distanceToLevelPercent(r_.distCm, cfg.tankEmptyCm, cfg.tankFullCm) : 0;
  r_.waterOk  = r_.distOk;
}

void SensorHub::updateSoil(uint32_t now) {
  if (!soilPowered_) {
    if ((uint32_t)(now - soilLast_) < SOIL_SAMPLE_PERIOD_MS) return;
    soilLast_ = now;
    digitalWrite(PIN_SOLO_POWER, HIGH);
    soilPowered_ = true;
    soilPoweredAt_ = now;
    return;
  }
  if ((uint32_t)(now - soilPoweredAt_) < SOIL_SETTLE_MS) return;

  uint32_t acc = 0;
  for (int i = 0; i < SOIL_ADC_OVERSAMPLE; i++) acc += analogRead(PIN_SOLO_ADC);
  digitalWrite(PIN_SOLO_POWER, LOW);
  soilPowered_ = false;
  const float avg = (float)acc / SOIL_ADC_OVERSAMPLE;

  if (soilRawValid(avg)) {
    soilBadStreak_ = 0;
    soilRing_[soilIdx_] = avg;
    soilIdx_ = (soilIdx_ + 1) % SOIL_FILTER_WINDOW;
    if (soilCount_ < SOIL_FILTER_WINDOW) soilCount_++;
    if (soilCount_ >= 3) {
      r_.soilRaw = medianOf(soilRing_, soilCount_);
      r_.soilRawOk = true;
    }
  } else if (++soilBadStreak_ >= 3) {
    soilCount_ = soilIdx_ = 0;
    r_.soilRawOk = false;
  }
}

void SensorHub::updateDht(uint32_t now) {
  if ((uint32_t)(now - dhtLast_) >= DHT_SAMPLE_PERIOD_MS) {
    dhtLast_ = now;
    const float h = dht.readHumidity();
    const float t = dht.readTemperature();
    const bool ok = !isnan(h) && !isnan(t) && h >= 0 && h <= 100 && t >= -40 && t <= 80;
    if (ok) {
      dhtTemp_ = t; dhtHum_ = h;
      dhtLastOk_ = now; dhtEverOk_ = true; dhtBadStreak_ = 0;
    } else {
      dhtBadStreak_++; dhtFailTotal_++;
    }
  }
  // Dado só é válido se for recente: sensor desconectado => invalida em 30 s.
  const bool fresh = dhtEverOk_ && (uint32_t)(now - dhtLastOk_) < DHT_STALE_MS;
  r_.tempOk = r_.airOk = fresh;
  if (fresh) { r_.tempC = dhtTemp_; r_.airHumPct = dhtHum_; }
}

float SensorHub::pingOnceCm() {
  digitalWrite(PIN_US_TRIG, LOW);
  delayMicroseconds(2);
  digitalWrite(PIN_US_TRIG, HIGH);
  delayMicroseconds(10);
  digitalWrite(PIN_US_TRIG, LOW);
  const uint32_t us = pulseIn(PIN_US_ECHO, HIGH, ULTRASONIC_TIMEOUT_US);
  if (us == 0) return NAN;
  const float cm = echoToCm(us, r_.tempOk ? r_.tempC : NAN);
  if (cm < ULTRASONIC_MIN_CM || cm > ULTRASONIC_MAX_CM) return NAN;
  return cm;
}

void SensorHub::updateUltrasonic(uint32_t now) {
  if ((uint32_t)(now - usLast_) < ULTRASONIC_PING_PERIOD_MS) return;
  usLast_ = now;

  usRing_[usIdx_] = pingOnceCm();
  usIdx_ = (usIdx_ + 1) % ULTRASONIC_WINDOW;

  float good[ULTRASONIC_WINDOW];
  int n = 0;
  for (uint8_t i = 0; i < ULTRASONIC_WINDOW; i++)
    if (!isnan(usRing_[i])) good[n++] = usRing_[i];

  if (n >= ULTRASONIC_MIN_VALID_PINGS) { r_.distCm = medianOf(good, n); r_.distOk = true; }
  else                                  { r_.distOk = false; }
}

void SensorHub::updateLdr(uint32_t now) {
  if ((uint32_t)(now - ldrLast_) < LDR_SAMPLE_PERIOD_MS) return;
  ldrLast_ = now;

  uint32_t l = 0, r = 0;
  for (int i = 0; i < LDR_ADC_OVERSAMPLE; i++) {
    l += analogRead(PIN_LDR_LEFT);
    r += analogRead(PIN_LDR_RIGHT);
  }
  const float rawL = (float)l / LDR_ADC_OVERSAMPLE;
  const float rawR = (float)r / LDR_ADC_OVERSAMPLE;

  r_.ldrLeftPct  = rawL * 100.0f / 4095.0f;
  r_.ldrRightPct = rawR * 100.0f / 4095.0f;
  r_.ldrSaturated = rawL >= LDR_SATURATED_RAW || rawR >= LDR_SATURATED_RAW;
  r_.ldrOk = true;
}

void SensorHub::updateRainFloat(uint32_t now) {
  if ((uint32_t)(now - floatLast_) < RAIN_FLOAT_SAMPLE_MS) return;
  floatLast_ = now;

  const bool level = digitalRead(PIN_RAIN_FLOAT) != 0;
  const bool wetNow = RAIN_FLOAT_ACTIVE_LOW ? !level : level;
  r_.rainWater = rainFlag_.update(now, wetNow, RAIN_FLOAT_WET_CONFIRM_MS, RAIN_FLOAT_DRY_CONFIRM_MS);
}
