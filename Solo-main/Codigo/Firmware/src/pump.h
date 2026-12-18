#pragma once

#include <stdint.h>
#include "config.h"

// Uma instância por bomba/relé: irrigação (PIN_RELE) e reabastecimento (PIN_RELE_REFILL).
class PumpDriver {
 public:
  // Chamar como PRIMEIRA instrução do setup(), uma vez por bomba.
  void begin(uint8_t pin = PIN_RELE, uint32_t hardLimitMs = PUMP_HARD_LIMIT_MS);

  void set(bool on, uint32_t nowMs);

  bool update(uint32_t nowMs);

  // Limpa a falha do driver (chamado depois que o usuário executa reset_faults).
  void clearFault() { faulted_ = false; faultText_ = ""; mismatch_ = 0; }

  bool isOn() const { return on_; }
  bool faulted() const { return faulted_; }
  const char* faultText() const { return faultText_; }

 private:
  void drive(bool on);
  uint8_t  pin_ = PIN_RELE;
  uint32_t hardLimitMs_ = PUMP_HARD_LIMIT_MS;
  bool on_ = false;
  bool faulted_ = false;
  const char* faultText_ = "";
  uint32_t onSince_ = 0;
  uint32_t lastCmdMs_ = 0;
  uint8_t  mismatch_ = 0;
};
