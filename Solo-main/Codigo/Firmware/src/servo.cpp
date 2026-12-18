#include "servo.h"
#include "config.h"

#include <Arduino.h>

namespace {
constexpr uint8_t  kResBits = 16;
constexpr uint32_t kPeriodUs = 1000000UL / SERVO_PWM_HZ;
}

void ServoDriver::begin() {
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcAttachChannel(PIN_SERVO, SERVO_PWM_HZ, kResBits, SERVO_LEDC_CHANNEL);
  ledcWrite(PIN_SERVO, 0);
#else
  ledcSetup(SERVO_LEDC_CHANNEL, SERVO_PWM_HZ, kResBits);
  ledcAttachPin(PIN_SERVO, SERVO_LEDC_CHANNEL);
  ledcWrite(SERVO_LEDC_CHANNEL, 0);
#endif
  ready_ = true;
  deg_ = -1;
}

void ServoDriver::writeUs(uint32_t us) {
  const uint32_t duty = (uint32_t)(((uint64_t)us * ((1UL << kResBits) - 1)) / kPeriodUs);
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcWrite(PIN_SERVO, duty);
#else
  ledcWrite(SERVO_LEDC_CHANNEL, duty);
#endif
}

void ServoDriver::write(int deg) {
  if (!ready_) return;
  if (deg < 0) deg = 0;
  if (deg > 180) deg = 180;
  if (deg == deg_) return;
  deg_ = deg;
  writeUs(SERVO_PULSE_MIN_US + (uint32_t)deg * (SERVO_PULSE_MAX_US - SERVO_PULSE_MIN_US) / 180UL);
}

void ServoDriver::release() {
  if (!ready_) return;
  deg_ = -1;
  writeUs(0);
}
