#pragma once

#include <stddef.h>
#include <stdint.h>
#include "types.h"

enum class RemoteTopic : uint8_t { Telemetry = 0, Resp = 1 };

class RemoteLink {
 public:
  // Cria as filas e a task. Seguro chamar com a conexão desabilitada.
  void begin(const RemoteConfig& cfg);

  // Aplica nova configuração (chamar quando set_remote mudar algo). Reinicia Wi-Fi/MQTT.
  void applyConfig(const RemoteConfig& cfg);

  // true se há broker conectado (só então vale a pena publicar).
  bool mqttConnected() const;

  bool publish(RemoteTopic topic, const char* json, size_t len);

  // Remove o próximo comando recebido em <base>/cmd. false se não houver.
  bool popCommand(char* out, size_t cap);

  // Foto do estado atual (Wi-Fi/IP/RSSI/MQTT).
  RemoteStatus status() const;
};
