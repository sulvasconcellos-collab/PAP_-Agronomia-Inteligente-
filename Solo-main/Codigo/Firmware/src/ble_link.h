#pragma once

#include <stddef.h>
#include <stdint.h>

class BleLink {
 public:
  void begin();

  // Chamar a cada iteração do loop(): envia, no máximo, um pedaço por chamada.
  void loop(uint32_t nowMs);

  bool connected() const;
  bool clientPresent() const;

  // Remove a próxima linha completa recebida (sem '\n'). false se não houver.
  bool popLine(char* out, size_t cap);

  // Enfileira bytes para envio. false se a fila estiver cheia (mensagem descartada).
  bool send(const char* data, size_t len);

  // true UMA vez após cada desconexão (para parar irrigação manual, etc.).
  bool takeDisconnectEvent();
  // true UMA vez após cada conexão (para enviar a configuração inicial).
  bool takeConnectEvent();
};
