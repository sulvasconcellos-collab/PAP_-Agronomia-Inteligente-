#include "pump.h"
#include "config.h"

#include <Arduino.h>

#if RELAY_ACTIVE_LOW
  #define RELAY_LEVEL_ON   LOW
  #define RELAY_LEVEL_OFF  HIGH
#else
  #define RELAY_LEVEL_ON   HIGH
  #define RELAY_LEVEL_OFF  LOW
#endif

#if RELAY_OPEN_DRAIN_MODE && !RELAY_ACTIVE_LOW
  #error "RELAY_OPEN_DRAIN_MODE só faz sentido com RELAY_ACTIVE_LOW = 1"
#endif

void PumpDriver::drive(bool on) {
#if RELAY_OPEN_DRAIN_MODE
  if (on) { digitalWrite(pin_, LOW); pinMode(pin_, OUTPUT); }
  else    { pinMode(pin_, INPUT); }
#else
  digitalWrite(pin_, on ? RELAY_LEVEL_ON : RELAY_LEVEL_OFF);
#endif
}

void PumpDriver::begin(uint8_t pin, uint32_t hardLimitMs) {
  pin_ = pin;
  hardLimitMs_ = hardLimitMs;
#if RELAY_OPEN_DRAIN_MODE
  pinMode(pin_, INPUT);
#else
  digitalWrite(pin_, RELAY_LEVEL_OFF);
  pinMode(pin_, OUTPUT);
#endif
  on_ = false;
  faulted_ = false;
}

void PumpDriver::set(bool on, uint32_t now) {
  if (faulted_) on = false;
  if (on == on_) return;
  on_ = on;
  if (on) onSince_ = now;
  lastCmdMs_ = now;
  mismatch_ = 0;
  drive(on);
}

bool PumpDriver::update(uint32_t now) {
  if (faulted_) { drive(false); return false; }

  // 1) Limite absoluto de tempo ligado (defesa contra bug na lógica de cima).
  if (on_ && (uint32_t)(now - onSince_) >= hardLimitMs_) {
    on_ = false; drive(false);
    faulted_ = true; faultText_ = "hard_time_limit";
    return false;
  }

#if !RELAY_OPEN_DRAIN_MODE
  // 2) Releitura do pino (só vale para saída push-pull). Espera 50 ms após o comando.
  if ((uint32_t)(now - lastCmdMs_) >= 50) {
    const int expected = on_ ? RELAY_LEVEL_ON : RELAY_LEVEL_OFF;
    if (digitalRead(pin_) != expected) {
      if (++mismatch_ >= 3) {
        on_ = false; drive(false);
        faulted_ = true; faultText_ = "gpio_mismatch";
        return false;
      }
    } else {
      mismatch_ = 0;
    }
  }
#endif
  return true;
}
