#include "remote_link.h"
#include "certs.h"
#include "config.h"

#include <Arduino.h>
#include <PubSubClient.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <string.h>
#include <time.h>

namespace {

constexpr size_t OUT_MSG_CAP = 768;
constexpr size_t CMD_MSG_CAP = 320;

struct OutMsg { uint8_t topic; uint16_t len; char data[OUT_MSG_CAP]; };
struct CmdMsg { uint16_t len; char data[CMD_MSG_CAP]; };

QueueHandle_t     g_outQ = nullptr;
QueueHandle_t     g_cmdQ = nullptr;
SemaphoreHandle_t g_mtx = nullptr;

RemoteConfig g_cfg;
RemoteStatus g_status;
uint32_t     g_cfgVersion = 0;

WiFiClient       g_plain;
WiFiClientSecure g_secure;
PubSubClient     g_mqtt;

char g_base[48];
char g_tCmd[64], g_tTel[64], g_tResp[64], g_tStatus[64];

void lock()   { xSemaphoreTake(g_mtx, portMAX_DELAY); }
void unlock() { xSemaphoreGive(g_mtx); }

void onMessage(char* topic, uint8_t* payload, unsigned int len) {
  if (strcmp(topic, g_tCmd) != 0) return;
  if (len == 0 || len >= CMD_MSG_CAP) return;
  CmdMsg m;
  m.len = (uint16_t)len;
  memcpy(m.data, payload, len);
  m.data[len] = '\0';
  xQueueSend(g_cmdQ, &m, 0);
}

void buildTopics(const char* id) {
  snprintf(g_base, sizeof g_base, "%s/%s", MQTT_TOPIC_ROOT, id);
  snprintf(g_tCmd, sizeof g_tCmd, "%s/cmd", g_base);
  snprintf(g_tTel, sizeof g_tTel, "%s/telemetry", g_base);
  snprintf(g_tResp, sizeof g_tResp, "%s/resp", g_base);
  snprintf(g_tStatus, sizeof g_tStatus, "%s/status", g_base);
}

void setMqttState(bool connected) {
  lock();
  g_status.mqttConnected = connected;
  unlock();
}

bool timeIsValid() { return time(nullptr) > 1700000000; }

void drainOutQueue() {
  OutMsg m;
  while (xQueueReceive(g_outQ, &m, 0) == pdTRUE) {}
}

void networkTask(void*) {
  uint32_t seenVersion = 0xFFFFFFFFUL;
  RemoteConfig cfg = RemoteConfig::defaults();
  uint32_t wifiStartMs = 0, mqttNextMs = 0, mqttBackoff = MQTT_RETRY_MIN_MS;
  uint32_t ntpStartMs = 0;
  bool wifiBegun = false, ntpStarted = false;

  for (;;) {
    // ---- 1) configuração mudou?
    lock();
    const uint32_t ver = g_cfgVersion;
    if (ver != seenVersion) cfg = g_cfg;
    unlock();
    if (ver != seenVersion) {
      seenVersion = ver;
      if (g_mqtt.connected()) g_mqtt.disconnect();
      setMqttState(false);
      WiFi.disconnect(true, false);
      wifiBegun = false;
      mqttBackoff = MQTT_RETRY_MIN_MS;
      mqttNextMs = 0;
      lock(); g_status.wifiConnected = false; g_status.ip[0] = '\0'; g_status.rssi = 0; unlock();
      buildTopics(cfg.deviceId);
    }

    if (!cfg.enabled) { vTaskDelay(pdMS_TO_TICKS(500)); continue; }

    const uint32_t now = millis();

    // ---- 2) Wi-Fi
    if (!wifiBegun) {
      WiFi.mode(WIFI_STA);
      WiFi.setAutoReconnect(true);
      WiFi.persistent(false);
      WiFi.begin(cfg.ssid, cfg.wifiPass[0] ? cfg.wifiPass : nullptr);
      wifiBegun = true;
      wifiStartMs = now;
    }
    if (WiFi.status() != WL_CONNECTED) {
      lock(); g_status.wifiConnected = false; g_status.ip[0] = '\0'; unlock();
      setMqttState(false);
      if ((uint32_t)(now - wifiStartMs) >= WIFI_RETRY_MS) {
        WiFi.disconnect(false, false);
        WiFi.begin(cfg.ssid, cfg.wifiPass[0] ? cfg.wifiPass : nullptr);
        wifiStartMs = now;
      }
      vTaskDelay(pdMS_TO_TICKS(250));
      continue;
    }
    {
      const IPAddress ip = WiFi.localIP();
      lock();
      g_status.wifiConnected = true;
      g_status.rssi = WiFi.RSSI();
      snprintf(g_status.ip, sizeof g_status.ip, "%u.%u.%u.%u", ip[0], ip[1], ip[2], ip[3]);
      unlock();
    }

    // ---- 3) hora (necessária para validar a data do certificado TLS)
    if (cfg.mqttTls && !MQTT_TLS_INSECURE && !timeIsValid()) {
      if (!ntpStarted) { configTime(0, 0, "pool.ntp.org", "time.google.com"); ntpStarted = true; ntpStartMs = now; }
      if ((uint32_t)(now - ntpStartMs) > NTP_WAIT_MS) { ntpStarted = false; }
      vTaskDelay(pdMS_TO_TICKS(250));
      continue;
    }

    // ---- 4) MQTT
    if (!g_mqtt.connected()) {
      setMqttState(false);
      if ((int32_t)(now - mqttNextMs) < 0) { vTaskDelay(pdMS_TO_TICKS(100)); continue; }

      if (cfg.mqttTls) {
#if MQTT_TLS_INSECURE
        g_secure.setInsecure();
#else
        g_secure.setCACert(ISRG_ROOT_X1_PEM);
#endif
        g_secure.setTimeout(MQTT_SOCKET_TIMEOUT_S);
        g_mqtt.setClient(g_secure);
      } else {
        g_plain.setTimeout(MQTT_SOCKET_TIMEOUT_S);
        g_mqtt.setClient(g_plain);
      }
      g_mqtt.setServer(cfg.mqttHost, cfg.mqttPort);
      g_mqtt.setKeepAlive(MQTT_KEEPALIVE_S);
      g_mqtt.setSocketTimeout(MQTT_SOCKET_TIMEOUT_S);
      g_mqtt.setBufferSize(MQTT_BUFFER_BYTES);
      g_mqtt.setCallback(onMessage);

      char clientId[40];
      snprintf(clientId, sizeof clientId, "domotica-%s", cfg.deviceId);
      const bool ok = g_mqtt.connect(clientId,
                                     cfg.mqttUser[0] ? cfg.mqttUser : nullptr,
                                     cfg.mqttUser[0] ? cfg.mqttPass : nullptr,
                                     g_tStatus, 1, true, "offline");
      if (ok) {
        g_mqtt.publish(g_tStatus, "online", true);
        g_mqtt.subscribe(g_tCmd);
        mqttBackoff = MQTT_RETRY_MIN_MS;
        setMqttState(true);
        drainOutQueue();
      } else {
        mqttNextMs = millis() + mqttBackoff;
        mqttBackoff = mqttBackoff * 2 > MQTT_RETRY_MAX_MS ? MQTT_RETRY_MAX_MS : mqttBackoff * 2;
        g_secure.stop();
        g_plain.stop();
      }
      continue;
    }

    // ---- 5) conectado: atende o broker e despacha a fila de saída
    g_mqtt.loop();
    OutMsg m;
    while (xQueueReceive(g_outQ, &m, 0) == pdTRUE) {
      const char* t = (m.topic == (uint8_t)RemoteTopic::Telemetry) ? g_tTel : g_tResp;
      g_mqtt.publish(t, (const uint8_t*)m.data, m.len, false);
    }
    vTaskDelay(pdMS_TO_TICKS(20));
  }
}

}

void RemoteLink::begin(const RemoteConfig& cfg) {
  g_mtx = xSemaphoreCreateMutex();
  g_outQ = xQueueCreate(6, sizeof(OutMsg));
  g_cmdQ = xQueueCreate(4, sizeof(CmdMsg));
  g_cfg = cfg;
  g_cfgVersion = 1;
  buildTopics(cfg.deviceId);
  // Núcleo 0 (o loop() do Arduino roda no núcleo 1); prioridade baixa.
  xTaskCreatePinnedToCore(networkTask, "remote", REMOTE_TASK_STACK_BYTES, nullptr, 1, nullptr, 0);
}

void RemoteLink::applyConfig(const RemoteConfig& cfg) {
  lock();
  g_cfg = cfg;
  g_cfgVersion++;
  unlock();
}

bool RemoteLink::mqttConnected() const {
  lock();
  const bool c = g_status.mqttConnected;
  unlock();
  return c;
}

bool RemoteLink::publish(RemoteTopic topic, const char* json, size_t len) {
  if (!mqttConnected()) return false;
  while (len > 0 && (json[len - 1] == '\n' || json[len - 1] == '\r')) len--;
  if (len == 0 || len >= OUT_MSG_CAP) return false;
  OutMsg m;
  m.topic = (uint8_t)topic;
  m.len = (uint16_t)len;
  memcpy(m.data, json, len);
  return xQueueSend(g_outQ, &m, 0) == pdTRUE;
}

bool RemoteLink::popCommand(char* out, size_t cap) {
  CmdMsg m;
  if (xQueueReceive(g_cmdQ, &m, 0) != pdTRUE) return false;
  if ((size_t)m.len + 1 > cap) return false;
  memcpy(out, m.data, m.len);
  out[m.len] = '\0';
  return true;
}

RemoteStatus RemoteLink::status() const {
  lock();
  const RemoteStatus s = g_status;
  unlock();
  return s;
}
