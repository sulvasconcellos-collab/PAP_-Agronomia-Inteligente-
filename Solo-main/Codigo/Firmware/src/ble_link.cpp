#include "ble_link.h"
#include "config.h"

#include <Arduino.h>
#include <NimBLEDevice.h>

namespace {

constexpr size_t RX_CAP = 1024;
constexpr size_t TX_CAP = 2048;

portMUX_TYPE g_mux = portMUX_INITIALIZER_UNLOCKED;

// Buffers circulares de bytes
uint8_t g_rx[RX_CAP];  size_t g_rxHead = 0, g_rxTail = 0;
uint8_t g_tx[TX_CAP];  size_t g_txHead = 0, g_txTail = 0;

volatile bool     g_connected = false;
volatile bool     g_subscribed = false;
volatile bool     g_connectEvt = false;
volatile bool     g_disconnectEvt = false;
volatile bool     g_flushRequest = false;
volatile uint16_t g_mtu = 23;
volatile uint16_t g_connHandle = 0xFFFF;
volatile bool     g_rxOverflow = false;

NimBLECharacteristic* g_txChar = nullptr;
uint32_t g_lastChunkMs = 0;

inline size_t used(size_t head, size_t tail, size_t cap) { return (tail + cap - head) % cap; }

class ServerCb : public NimBLEServerCallbacks {
  void onConnect(NimBLEServer*, NimBLEConnInfo& info) override {
    g_connHandle = info.getConnHandle();
    g_mtu = info.getMTU();
    g_connected = true;
    g_connectEvt = true;
  }
  void onDisconnect(NimBLEServer*, NimBLEConnInfo&, int) override {
    g_connected = false;
    g_subscribed = false;
    g_disconnectEvt = true;
    g_flushRequest = true;
    g_mtu = 23;
    NimBLEDevice::startAdvertising();
  }
  void onMTUChange(uint16_t mtu, NimBLEConnInfo&) override { g_mtu = mtu; }
};

class TxCb : public NimBLECharacteristicCallbacks {
  void onSubscribe(NimBLECharacteristic*, NimBLEConnInfo&, uint16_t subValue) override {
    g_subscribed = (subValue & 0x0001) != 0;
  }
};

class RxCb : public NimBLECharacteristicCallbacks {
  void onWrite(NimBLECharacteristic* c, NimBLEConnInfo&) override {
    const NimBLEAttValue& v = c->getValue();
    const uint8_t* d = v.data();
    const size_t n = v.length();
    portENTER_CRITICAL(&g_mux);
    for (size_t i = 0; i < n; i++) {
      const size_t next = (g_rxTail + 1) % RX_CAP;
      if (next == g_rxHead) { g_rxOverflow = true; break; }
      g_rx[g_rxTail] = d[i];
      g_rxTail = next;
    }
    portEXIT_CRITICAL(&g_mux);
  }
};

ServerCb g_serverCb;
TxCb     g_txCb;
RxCb     g_rxCb;

}

void BleLink::begin() {
  NimBLEDevice::init(BLE_DEVICE_NAME);
  NimBLEDevice::setMTU(BLE_PREFERRED_MTU);

#if BLE_REQUIRE_PAIRING
  NimBLEDevice::setSecurityAuth(true, true, true);
  NimBLEDevice::setSecurityIOCap(BLE_HS_IO_DISPLAY_ONLY);
  NimBLEDevice::setSecurityPasskey(BLE_PASSKEY);
  const uint32_t kTxProps = NIMBLE_PROPERTY::NOTIFY | NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::READ_ENC | NIMBLE_PROPERTY::READ_AUTHEN;
  const uint32_t kRxProps = NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_NR | NIMBLE_PROPERTY::WRITE_ENC | NIMBLE_PROPERTY::WRITE_AUTHEN;
#else
  const uint32_t kTxProps = NIMBLE_PROPERTY::NOTIFY | NIMBLE_PROPERTY::READ;
  const uint32_t kRxProps = NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_NR;
#endif

  NimBLEServer* server = NimBLEDevice::createServer();
  server->setCallbacks(&g_serverCb);

  NimBLEService* svc = server->createService(BLE_SERVICE_UUID);
  g_txChar = svc->createCharacteristic(BLE_TX_CHAR_UUID, kTxProps);
  g_txChar->setCallbacks(&g_txCb);
  NimBLECharacteristic* rx = svc->createCharacteristic(BLE_RX_CHAR_UUID, kRxProps);
  rx->setCallbacks(&g_rxCb);

  NimBLEAdvertising* adv = NimBLEDevice::getAdvertising();
  adv->enableScanResponse(true);
  adv->setName(BLE_DEVICE_NAME);
  adv->addServiceUUID(BLE_SERVICE_UUID);
  adv->start();
}

bool BleLink::connected() const { return g_connected && g_subscribed; }
bool BleLink::clientPresent() const { return g_connected; }

bool BleLink::takeConnectEvent()    { const bool v = g_connectEvt;    g_connectEvt = false;    return v; }
bool BleLink::takeDisconnectEvent() { const bool v = g_disconnectEvt; g_disconnectEvt = false; return v; }

bool BleLink::popLine(char* out, size_t cap) {
  bool got = false;
  portENTER_CRITICAL(&g_mux);
  // procura '\n'
  size_t i = g_rxHead;
  bool found = false;
  while (i != g_rxTail) {
    if (g_rx[i] == '\n') { found = true; break; }
    i = (i + 1) % RX_CAP;
  }
  if (found) {
    size_t w = 0;
    while (g_rxHead != i) {
      const uint8_t b = g_rx[g_rxHead];
      g_rxHead = (g_rxHead + 1) % RX_CAP;
      if (b != '\r' && w + 1 < cap) out[w++] = (char)b;
    }
    g_rxHead = (g_rxHead + 1) % RX_CAP;
    out[w] = '\0';
    got = true;
  } else if (g_rxOverflow) {
    g_rxHead = g_rxTail = 0;
    g_rxOverflow = false;
  }
  portEXIT_CRITICAL(&g_mux);
  return got;
}

bool BleLink::send(const char* data, size_t len) {
  bool ok = true;
  portENTER_CRITICAL(&g_mux);
  if (TX_CAP - 1 - used(g_txHead, g_txTail, TX_CAP) < len) {
    ok = false;
  } else {
    for (size_t i = 0; i < len; i++) { g_tx[g_txTail] = (uint8_t)data[i]; g_txTail = (g_txTail + 1) % TX_CAP; }
  }
  portEXIT_CRITICAL(&g_mux);
  return ok;
}

void BleLink::loop(uint32_t now) {
  if (g_flushRequest) {
    portENTER_CRITICAL(&g_mux);
    g_txHead = g_txTail = 0;
    g_rxHead = g_rxTail = 0;
    g_rxOverflow = false;
    g_flushRequest = false;
    portEXIT_CRITICAL(&g_mux);
    return;
  }
  if (!connected() || !g_txChar) return;
  if ((uint32_t)(now - g_lastChunkMs) < 12) return;

  size_t chunk = (size_t)g_mtu > 3 ? (size_t)g_mtu - 3 : 20;
  if (chunk > BLE_MAX_CHUNK) chunk = BLE_MAX_CHUNK;

  uint8_t buf[BLE_MAX_CHUNK];
  size_t n = 0;
  portENTER_CRITICAL(&g_mux);
  const size_t avail = used(g_txHead, g_txTail, TX_CAP);
  n = avail < chunk ? avail : chunk;
  for (size_t i = 0; i < n; i++) buf[i] = g_tx[(g_txHead + i) % TX_CAP];
  portEXIT_CRITICAL(&g_mux);
  if (n == 0) return;

  g_lastChunkMs = now;
  if (g_txChar->notify(buf, n, g_connHandle)) {
    portENTER_CRITICAL(&g_mux);
    g_txHead = (g_txHead + n) % TX_CAP;
    portEXIT_CRITICAL(&g_mux);
  }
}
