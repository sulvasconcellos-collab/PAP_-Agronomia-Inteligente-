#include <Arduino.h>
#include <esp_task_wdt.h>

#include "src/ble_link.h"
#include "src/command_handler.h"
#include "src/config.h"
#include "src/logic.h"
#include "src/protocol.h"
#include "src/pump.h"
#include "src/refill.h"
#include "src/remote_link.h"
#include "src/sensors.h"
#include "src/servo.h"
#include "src/settings_store.h"
#include "src/tracker.h"

static Settings              g_settings;
static SettingsStore         g_store;
static SensorHub             g_sensors;
static IrrigationController  g_ctrl;
static PumpDriver            g_pump;
static RefillController      g_refill;
static PumpDriver            g_refillPump;
static SunTracker            g_tracker;
static ServoDriver           g_servo;
static bool                  g_refillFaultLogged = false;
static BleLink               g_ble;
static RemoteLink            g_remote;
static RemoteConfig          g_remoteCfg;

static uint32_t g_seq = 0;
static uint32_t g_lastControl = 0, g_lastTelemetry = 0, g_lastLog = 0, g_lastRemoteTelemetry = 0;
static bool     g_wasSubscribed = false;
static bool     g_wasMqtt = false;

// Linha recebida pela porta serial (Monitor Serial aceita os mesmos comandos JSON do app).
static char   g_serialLine[320];
static size_t g_serialLen = 0;

enum class Channel { Ble, Serial, Mqtt };

static void emit(const char* msg, size_t n, Channel ch, RemoteTopic topic = RemoteTopic::Resp) {
  if (n == 0) return;
  if (ch == Channel::Ble) {
    if (g_ble.connected() && !g_ble.send(msg, n)) Serial.println(F("[ble] fila cheia: mensagem descartada"));
  } else if (ch == Channel::Mqtt) {
    if (g_remote.mqttConnected() && !g_remote.publish(topic, msg, n))
      Serial.println(F("[mqtt] fila cheia ou mensagem grande demais: descartada"));
  } else {
    Serial.print(msg);
  }
}

static void sendTelemetry(Channel ch, uint32_t now) {
  const Readings& r = g_sensors.readings();
  const SensorInputs in = g_sensors.inputs();

  TelemetryData t;
  t.seq = ++g_seq;
  t.uptimeS = now / 1000UL;
  t.soilValid = r.soilOk;     t.soilPct = r.soilPct;     t.soilRaw = r.soilRaw;
  t.tempValid = r.tempOk;     t.tempC = r.tempC;
  t.airValid = r.airOk;       t.airHumPct = r.airHumPct;
  t.waterValid = r.waterOk;   t.waterPct = r.waterPct;
  t.distValid = r.distOk;     t.waterDistCm = r.distCm;
  t.pumpOn = g_ctrl.pumpOn();
  t.pumpManual = g_ctrl.runIsManual();
  t.pumpRemainingS = g_ctrl.remainingS(now);
  t.cooldownRemainingS = g_ctrl.cooldownRemainingS(now);
  t.automaticMode = g_settings.automaticMode;
  t.pumpBlock = g_ctrl.blockReason(in);
  t.fault = faultName(g_ctrl.fault());

  t.refillOn = g_refill.on();
  t.refillManual = g_refill.runIsManual();
  t.refillRemainingS = g_refill.remainingS(now);
  t.refillAuto = g_settings.refillAuto;
  t.rainWater = in.rainHasWater;
  t.refillBlock = g_refill.blockReason(in);
  t.refillFault = refillFaultName(g_refill.fault());

  t.sunValid = g_tracker.haveLight();
  t.sunAngle = g_tracker.angle();
  t.sunLightPct = g_tracker.lightPct();
  t.sunLeftPct = g_tracker.leftPct();
  t.sunRightPct = g_tracker.rightPct();
  t.trackerAuto = g_settings.trackerAuto;
  t.sunState = trackerStateName(g_tracker.state());

  char buf[768];
  emit(buf, buildTelemetry(buf, sizeof buf, t), ch, RemoteTopic::Telemetry);
}

static void sendConfig(Channel ch) {
  char buf[768];
  emit(buf, buildConfig(buf, sizeof buf, g_settings), ch);
}

// Credenciais NUNCA saem daqui; e este estado só é enviado a canais locais.
static void sendRemoteInfo(Channel ch) {
  if (ch == Channel::Mqtt) return;
  char buf[640];
  emit(buf, buildRemoteInfo(buf, sizeof buf, g_remoteCfg, g_remote.status()), ch);
}

static void processLine(const char* line, Channel ch, uint32_t now) {
  if (line[0] == '\0') return;

  const Readings& r = g_sensors.readings();
  CommandContext ctx;
  ctx.settings = &g_settings;
  ctx.controller = &g_ctrl;
  ctx.refill = &g_refill;
  ctx.tracker = &g_tracker;
  ctx.nowMs = now;
  ctx.remote = &g_remoteCfg;
  ctx.local = (ch != Channel::Mqtt);
  ctx.inputs = g_sensors.inputs();
  ctx.soilRawOk = r.soilRawOk;  ctx.soilRaw = r.soilRaw;
  ctx.distOk = r.distOk;        ctx.distCm = r.distCm;

  char out[256];
  emit(out, handleCommand(line, ctx, out, sizeof out), ch);

  if (ctx.settingsChanged) g_store.save(g_settings);
  if (ctx.remoteChanged) {
    g_store.saveRemote(g_remoteCfg);
    g_remote.applyConfig(g_remoteCfg);
    Serial.println(F("[remoto] configuracao Wi-Fi/MQTT atualizada"));
  }
  if (ctx.wantRemote)      sendRemoteInfo(ch);
  if (ctx.wantConfig)      sendConfig(ch);
  if (ctx.wantTelemetry)   sendTelemetry(ch, now);
}

static void pollSerial(uint32_t now) {
  while (Serial.available()) {
    const char c = (char)Serial.read();
    if (c == '\n') {
      g_serialLine[g_serialLen] = '\0';
      processLine(g_serialLine, Channel::Serial, now);
      g_serialLen = 0;
    } else if (c != '\r') {
      if (g_serialLen + 1 < sizeof g_serialLine) g_serialLine[g_serialLen++] = c;
      else g_serialLen = 0;
    }
  }
}

static void printLog(uint32_t now) {
  const Readings& r = g_sensors.readings();
  const SensorInputs in = g_sensors.inputs();
  Serial.println(F("----------------------------------------"));
  if (r.soilOk)  Serial.printf("Solo     : %.0f%%  (ADC=%.0f)\n", r.soilPct, r.soilRaw);
  else           Serial.println(F("Solo     : FALHA NO SENSOR (leitura fora da faixa)"));
  if (r.tempOk)  Serial.printf("Ar       : %.1f C  /  %.0f%% UR\n", r.tempC, r.airHumPct);
  else           Serial.println(F("Ar       : FALHA NO DHT22"));
  if (r.waterOk) Serial.printf("Reserv.  : %.0f%%  (%.1f cm)\n", r.waterPct, r.distCm);
  else           Serial.println(F("Reserv.  : FALHA NO SENSOR ULTRASSONICO"));
  Serial.printf("Bomba    : %s%s | modo %s | bloqueio: %s | falha: %s\n",
                g_ctrl.pumpOn() ? "LIGADA" : "desligada",
                g_ctrl.runIsManual() ? " (manual)" : "",
                g_settings.automaticMode ? "automatico" : "manual",
                g_ctrl.blockReason(in), faultName(g_ctrl.fault()));
  Serial.printf("Chuva    : boia %s | bomba 2 %s%s | modo %s | bloqueio: %s | falha: %s\n",
                in.rainHasWater ? "COM agua" : "SEM agua",
                g_refill.on() ? "LIGADA" : "desligada", g_refill.runIsManual() ? " (manual)" : "",
                g_settings.refillAuto ? "automatico" : "manual",
                g_refill.blockReason(in), refillFaultName(g_refill.fault()));
  if (r.ldrOk)   Serial.printf("Sol      : servo %d graus | luz %.0f%% (E %.0f%% / D %.0f%%) | %s | %s\n",
                               g_tracker.angle(), g_tracker.lightPct(), g_tracker.leftPct(), g_tracker.rightPct(),
                               g_settings.trackerAuto ? "automatico" : "manual", trackerStateName(g_tracker.state()));
  else           Serial.println(F("Sol      : sem leitura dos LDR"));
  Serial.printf("BLE      : %s | uptime %lus\n",
                g_ble.connected() ? "app conectado" : (g_ble.clientPresent() ? "conectado (sem notificacoes)" : "aguardando"),
                (unsigned long)(now / 1000UL));
  if (!g_remoteCfg.enabled) {
    Serial.println(F("Remoto   : desativado (configure Wi-Fi/MQTT pelo app via Bluetooth)"));
  } else {
    const RemoteStatus rs = g_remote.status();
    Serial.printf("Remoto   : Wi-Fi %s%s%s | MQTT %s | id %s\n",
                  rs.wifiConnected ? "OK " : "desconectado", rs.wifiConnected ? rs.ip : "", "",
                  rs.mqttConnected ? "conectado" : "offline", g_remoteCfg.deviceId);
  }
}

static void startWatchdog() {
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  esp_task_wdt_config_t cfg = {};
  cfg.timeout_ms = WATCHDOG_TIMEOUT_S * 1000;
  cfg.idle_core_mask = 0;
  cfg.trigger_panic = true;
  if (esp_task_wdt_init(&cfg) == ESP_ERR_INVALID_STATE) esp_task_wdt_reconfigure(&cfg);
#else
  esp_task_wdt_init(WATCHDOG_TIMEOUT_S, true);
#endif
  esp_task_wdt_add(NULL);
}

void setup() {
  g_pump.begin();
  g_refillPump.begin(PIN_RELE_REFILL, REFILL_HARD_LIMIT_MS);

  Serial.begin(115200);
  Serial.println();
  Serial.println(F("=== Domotica: monitoramento de solo e irrigacao ==="));

  startWatchdog();

  if (g_store.load(&g_settings)) Serial.println(F("[cfg] configuracao carregada da flash"));
  else                           Serial.println(F("[cfg] usando valores padrao (calibre os sensores!)"));

  if (g_store.loadRemote(&g_remoteCfg)) Serial.println(F("[remoto] configuracao Wi-Fi/MQTT carregada"));
  else                                   Serial.println(F("[remoto] sem configuracao Wi-Fi/MQTT (use o app via Bluetooth)"));
  Serial.printf("[remoto] device_id: %s\n", g_remoteCfg.deviceId);

  g_sensors.begin();
  g_ctrl.begin(&g_settings, millis());
  g_refill.begin(&g_settings, millis());
  g_tracker.begin(&g_settings, millis());
  g_servo.begin();
  g_servo.write(g_tracker.angle());
  g_ble.begin();
  g_remote.begin(g_remoteCfg);

  Serial.printf("[ble] anunciando como \"%s\"\n", BLE_DEVICE_NAME);
  Serial.println(F("[dica] o Monitor Serial aceita os mesmos comandos JSON do app, ex.: {\"command\":\"get_status\"}"));
}

void loop() {
  const uint32_t now = millis();
  esp_task_wdt_reset();

  // 1) Sensores (cada um respeita seu próprio período; nenhum delay longo)
  g_sensors.update(now, g_settings);

  // 1b) Seguidor solar: o filtro e os passos têm relógio próprio (não dependem da taxa do loop)
  g_tracker.update(now, g_sensors.trackerInputs());
  g_servo.write(g_tracker.angle());

  // 2) Eventos de conexão BLE
  const bool sub = g_ble.connected();
  if (sub && !g_wasSubscribed) {
    sendConfig(Channel::Ble);
    sendTelemetry(Channel::Ble, now);
    g_lastTelemetry = now;
    Serial.println(F("[ble] app conectado"));
  }
  g_wasSubscribed = sub;
  if (g_ble.takeDisconnectEvent()) {
    g_ctrl.onClientDisconnected(now);
    Serial.println(F("[ble] app desconectado (anunciando novamente)"));
  }
  g_ble.takeConnectEvent();

  // 3) Comandos
  char line[320];
  while (g_ble.popLine(line, sizeof line)) processLine(line, Channel::Ble, now);
  while (g_remote.popCommand(line, sizeof line)) processLine(line, Channel::Mqtt, now);
  pollSerial(now);

  // 4) Controle da irrigação (10 Hz)
  if ((uint32_t)(now - g_lastControl) >= CONTROL_PERIOD_MS) {
    g_lastControl = now;
    g_ctrl.update(now, g_sensors.inputs());
    g_refill.update(now, g_sensors.inputs());
  }

  // 5) Bomba: aplica a decisão e supervisiona o driver
  if (g_pump.faulted() && g_ctrl.fault() == FaultCode::None) g_pump.clearFault();
  g_pump.set(g_ctrl.pumpOn(), now);
  if (!g_pump.update(now)) {
    g_ctrl.reportPumpDriverFault(now);
    Serial.printf("[bomba] FALHA DO DRIVER: %s — bomba desligada\n", g_pump.faultText());
  }

  // 5b) Bomba 2 (reabastecimento): mesmo esquema de driver supervisionado
  if (g_refillPump.faulted() && g_refill.fault() == RefillFault::None) g_refillPump.clearFault();
  g_refillPump.set(g_refill.on(), now);
  if (!g_refillPump.update(now)) {
    g_refill.reportDriverFault(now);
    if (!g_refillFaultLogged) {
      Serial.printf("[bomba 2] FALHA DO DRIVER: %s — bomba 2 desligada\n", g_refillPump.faultText());
      g_refillFaultLogged = true;
    }
  } else {
    g_refillFaultLogged = false;
  }

  // 6) Eventos da bomba -> app e log
  PumpEvent ev;
  while (g_ctrl.popEvent(&ev)) {
    const char* name = ev.started ? "pump_started" : "pump_stopped";
    const char* why = ev.started ? nullptr : stopReasonName(ev.reason);
    Serial.printf("[bomba] %s (%s)%s%s\n", ev.started ? "LIGADA" : "desligada",
                  ev.manual ? "manual" : "automatico", why ? " motivo: " : "", why ? why : "");
    char buf[160];
    const size_t evLen = buildEvent(buf, sizeof buf, name, ev.manual, why);
    emit(buf, evLen, Channel::Ble);
    emit(buf, evLen, Channel::Mqtt);
    sendTelemetry(Channel::Ble, now);
    sendTelemetry(Channel::Mqtt, now);
    g_lastTelemetry = now;
    g_lastRemoteTelemetry = now;
  }

  // 6b) Eventos do reabastecimento -> app e log
  RefillEvent rev;
  while (g_refill.popEvent(&rev)) {
    const char* name = rev.started ? "refill_started" : "refill_stopped";
    const char* why = rev.started ? nullptr : refillStopName(rev.reason);
    Serial.printf("[bomba 2] %s (%s)%s%s\n", rev.started ? "LIGADA" : "desligada",
                  rev.manual ? "manual" : "automatico", why ? " motivo: " : "", why ? why : "");
    char buf[160];
    const size_t evLen = buildEvent(buf, sizeof buf, name, rev.manual, why);
    emit(buf, evLen, Channel::Ble);
    emit(buf, evLen, Channel::Mqtt);
    sendTelemetry(Channel::Ble, now);
    sendTelemetry(Channel::Mqtt, now);
    g_lastTelemetry = now;
    g_lastRemoteTelemetry = now;
  }

  // 7) Telemetria periódica e log
  if (g_ble.connected() && (uint32_t)(now - g_lastTelemetry) >= TELEMETRY_PERIOD_MS) {
    g_lastTelemetry = now;
    sendTelemetry(Channel::Ble, now);
  }
  const bool mq = g_remote.mqttConnected();
  if (mq && (!g_wasMqtt || (uint32_t)(now - g_lastRemoteTelemetry) >= REMOTE_TELEMETRY_PERIOD_MS)) {
    g_lastRemoteTelemetry = now;
    sendTelemetry(Channel::Mqtt, now);
    if (!g_wasMqtt) Serial.println(F("[mqtt] broker conectado"));
  }
  if (!mq && g_wasMqtt) Serial.println(F("[mqtt] broker desconectado (irrigacao automatica segue normalmente)"));
  g_wasMqtt = mq;
  if ((uint32_t)(now - g_lastLog) >= SERIAL_LOG_PERIOD_MS) {
    g_lastLog = now;
    printLog(now);
  }

  // 8) Envia o próximo pedaço da fila BLE
  g_ble.loop(now);
}
