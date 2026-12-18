#include "command_handler.h"
#include "protocol.h"

#include <ArduinoJson.h>
#include <string.h>
#include <math.h>

namespace {

int readNumber(JsonDocument& doc, const char* key, double lo, double hi, double* dst) {
  JsonVariant v = doc[key];
  if (v.isNull()) return 0;
  if (!(v.is<double>() || v.is<float>() || v.is<long>() || v.is<int>())) return -1;
  const double d = v.as<double>();
  if (!isfinite(d) || d < lo || d > hi) return -1;
  *dst = d;
  return 1;
}

// Lê uma string opcional. 0 = ausente, 1 = lida (copiada), -1 = inválida/grande demais.
int readString(JsonDocument& doc, const char* key, char* dst, size_t cap) {
  JsonVariant v = doc[key];
  if (v.isNull()) return 0;
  if (!v.is<const char*>()) return -1;
  const char* s = v.as<const char*>();
  if (strlen(s) + 1 > cap) return -1;
  strcpy(dst, s);
  return 1;
}

bool isLocalOnly(const char* cmd) {
  static const char* const kList[] = {"set_config", "calibrate", "set_remote", "get_remote", "reset_faults"};
  for (const char* n : kList) if (!strcmp(cmd, n)) return true;
  return false;
}

size_t nack(char* out, size_t cap, bool hasId, int32_t id, const char* cmd, const char* err) {
  return buildAck(out, cap, hasId, id, cmd, false, err);
}
size_t okack(char* out, size_t cap, bool hasId, int32_t id, const char* cmd) {
  return buildAck(out, cap, hasId, id, cmd, true, nullptr);
}

}

size_t handleCommand(const char* line, CommandContext& ctx, char* out, size_t cap) {
  JsonDocument doc;
  if (deserializeJson(doc, line) != DeserializationError::Ok || !doc.is<JsonObject>())
    return nack(out, cap, false, 0, "", "invalid_json");

  const bool hasId = doc["id"].is<int32_t>();
  const int32_t id = hasId ? doc["id"].as<int32_t>() : 0;

  if (!doc["command"].is<const char*>())
    return nack(out, cap, hasId, id, "", "missing_command");
  const char* cmd = doc["command"].as<const char*>();

  Settings& S = *ctx.settings;
  IrrigationController& C = *ctx.controller;

  if (!ctx.local && isLocalOnly(cmd)) return nack(out, cap, hasId, id, cmd, "local_only");

  // ---------------------------------------------------------------- pump_on
  if (!strcmp(cmd, "pump_on")) {
    if (doc["mode"].is<const char*>() && strcmp(doc["mode"].as<const char*>(), "manual") != 0)
      return nack(out, cap, hasId, id, cmd, "invalid_mode");
    double dur = 0;
    const int r = readNumber(doc, "duration_s", 1, 65535, &dur);
    if (r < 0) return nack(out, cap, hasId, id, cmd, "invalid_value");

    const StartError e = C.requestManualStart(ctx.nowMs, ctx.inputs, (uint16_t)dur, !ctx.local);
    ctx.wantTelemetry = true;
    if (e == StartError::None || e == StartError::AlreadyOn)
      return okack(out, cap, hasId, id, cmd);
    return nack(out, cap, hasId, id, cmd, startErrorName(e));
  }

  // --------------------------------------------------------------- pump_off
  if (!strcmp(cmd, "pump_off")) {
    C.requestStop(ctx.nowMs);
    ctx.wantTelemetry = true;
    return okack(out, cap, hasId, id, cmd);
  }

  if (!strcmp(cmd, "refill_on")) {
    if (!ctx.refill) return nack(out, cap, hasId, id, cmd, "unknown_command");
    double dur = 0;
    const int r = readNumber(doc, "duration_s", 1, 65535, &dur);
    if (r < 0) return nack(out, cap, hasId, id, cmd, "invalid_value");

    const RefillStartError e = ctx.refill->requestManualStart(ctx.nowMs, ctx.inputs, (uint16_t)dur);
    ctx.wantTelemetry = true;
    if (e == RefillStartError::None || e == RefillStartError::AlreadyOn)
      return okack(out, cap, hasId, id, cmd);
    return nack(out, cap, hasId, id, cmd, refillStartErrorName(e));
  }

  if (!strcmp(cmd, "refill_off")) {
    if (!ctx.refill) return nack(out, cap, hasId, id, cmd, "unknown_command");
    ctx.refill->requestStop(ctx.nowMs);
    ctx.wantTelemetry = true;
    return okack(out, cap, hasId, id, cmd);
  }

  if (!strcmp(cmd, "set_refill_mode")) {
    if (!ctx.refill) return nack(out, cap, hasId, id, cmd, "unknown_command");
    if (!doc["mode"].is<const char*>()) return nack(out, cap, hasId, id, cmd, "invalid_mode");
    const char* m = doc["mode"].as<const char*>();
    bool autoMode;
    if      (!strcmp(m, "auto"))   autoMode = true;
    else if (!strcmp(m, "manual")) autoMode = false;
    else return nack(out, cap, hasId, id, cmd, "invalid_mode");

    if (S.refillAuto != autoMode) {
      S.refillAuto = autoMode;
      ctx.settingsChanged = true;
    }
    if (autoMode) ctx.refill->clearAutoHold();
    // Ao sair do automático, um ciclo automático em andamento é interrompido.
    else if (ctx.refill->on() && !ctx.refill->runIsManual()) ctx.refill->requestStop(ctx.nowMs);
    ctx.wantTelemetry = true;
    ctx.wantConfig = true;
    return okack(out, cap, hasId, id, cmd);
  }

  if (!strcmp(cmd, "set_tracker")) {
    if (!ctx.tracker) return nack(out, cap, hasId, id, cmd, "unknown_command");
    const bool hasMode = !doc["mode"].isNull();
    bool wantAuto = S.trackerAuto;
    if (hasMode) {
      if (!doc["mode"].is<const char*>()) return nack(out, cap, hasId, id, cmd, "invalid_mode");
      const char* m = doc["mode"].as<const char*>();
      if      (!strcmp(m, "auto"))   wantAuto = true;
      else if (!strcmp(m, "manual")) wantAuto = false;
      else return nack(out, cap, hasId, id, cmd, "invalid_mode");
    }
    double angle = 0;
    const int ra = readNumber(doc, "angle", 0, 180, &angle);
    if (ra < 0) return nack(out, cap, hasId, id, cmd, "invalid_value");
    if (!hasMode && ra == 0) return nack(out, cap, hasId, id, cmd, "invalid_value");
    if (ra > 0) {
      if (hasMode && wantAuto) return nack(out, cap, hasId, id, cmd, "invalid_value");
      wantAuto = false;
    }

    if (S.trackerAuto != wantAuto) {
      S.trackerAuto = wantAuto;
      ctx.settingsChanged = true;
    }
    if (ra > 0) ctx.tracker->setManualAngle((int)lround(angle));
    ctx.wantTelemetry = true;
    ctx.wantConfig = true;
    return okack(out, cap, hasId, id, cmd);
  }

  // --------------------------------------------------------------- set_mode
  if (!strcmp(cmd, "set_mode")) {
    if (!doc["mode"].is<const char*>()) return nack(out, cap, hasId, id, cmd, "invalid_mode");
    const char* m = doc["mode"].as<const char*>();
    bool autoMode;
    if      (!strcmp(m, "auto"))   autoMode = true;
    else if (!strcmp(m, "manual")) autoMode = false;
    else return nack(out, cap, hasId, id, cmd, "invalid_mode");

    if (S.automaticMode != autoMode) {
      S.automaticMode = autoMode;
      ctx.settingsChanged = true;
    }
    // Ao sair do automático, um ciclo automático em andamento é interrompido.
    if (!autoMode && C.pumpOn() && !C.runIsManual()) C.requestStop(ctx.nowMs);
    ctx.wantTelemetry = true;
    ctx.wantConfig = true;
    return okack(out, cap, hasId, id, cmd);
  }

  // ------------------------------------------------------------- set_config
  if (!strcmp(cmd, "set_config")) {
    Settings n = S;
    double v;
    int r;
    bool bad = false;
#define NUM(key, lo, hi, field, T) \
    r = readNumber(doc, key, lo, hi, &v); if (r < 0) bad = true; else if (r > 0) n.field = (T)lround(v);
    NUM("soil_dry_pct",    0, 100,   soilDryPct,    uint8_t)
    NUM("soil_target_pct", 0, 100,   soilTargetPct, uint8_t)
    NUM("water_low_pct",   0, 100,   waterLowPct,   uint8_t)
    NUM("water_block_pct", 0, 100,   waterBlockPct, uint8_t)
    NUM("max_run_s",       1, 65535, maxRunS,       uint16_t)
    NUM("manual_run_s",    1, 65535, manualRunS,    uint16_t)
    NUM("cooldown_s",      0, 65535, cooldownS,     uint16_t)
    NUM("refill_start_pct",      0, 100,   refillStartPct,      uint8_t)
    NUM("refill_stop_pct",       0, 100,   refillStopPct,       uint8_t)
    NUM("refill_max_run_s",      1, 65535, refillMaxRunS,       uint16_t)
    NUM("tracker_min_deg",       0, 180,   trackerMinDeg,       uint8_t)
    NUM("tracker_max_deg",       0, 180,   trackerMaxDeg,       uint8_t)
    NUM("tracker_deadband_pct",  0, 100,   trackerDeadbandPct,  uint8_t)
#undef NUM
    JsonVariant inv = doc["tracker_invert"];
    if (!inv.isNull()) { if (inv.is<bool>()) n.trackerInvert = inv.as<bool>(); else bad = true; }
    if (bad) return nack(out, cap, hasId, id, cmd, "invalid_value");

    const char* err = nullptr;
    if (!n.validate(&err)) return nack(out, cap, hasId, id, cmd, err);
    S = n;
    ctx.settingsChanged = true;
    ctx.wantConfig = true;
    return okack(out, cap, hasId, id, cmd);
  }

  // -------------------------------------------------------------- calibrate
  if (!strcmp(cmd, "calibrate")) {
    if (!doc["target"].is<const char*>()) return nack(out, cap, hasId, id, cmd, "invalid_target");
    const char* t = doc["target"].as<const char*>();

    const bool soil = !strcmp(t, "soil_dry") || !strcmp(t, "soil_wet");
    const bool tank = !strcmp(t, "tank_empty") || !strcmp(t, "tank_full");
    if (!soil && !tank) return nack(out, cap, hasId, id, cmd, "invalid_target");

    double val = 0;
    const int r = readNumber(doc, "value", 0, 4095, &val);
    if (r < 0) return nack(out, cap, hasId, id, cmd, "invalid_value");
    if (r == 0) {
      if (soil) { if (!ctx.soilRawOk) return nack(out, cap, hasId, id, cmd, "sensor_unavailable"); val = ctx.soilRaw; }
      else      { if (!ctx.distOk)    return nack(out, cap, hasId, id, cmd, "sensor_unavailable"); val = ctx.distCm;  }
    }

    Settings n = S;
    if      (!strcmp(t, "soil_dry"))   n.soilRawDry  = (float)val;
    else if (!strcmp(t, "soil_wet"))   n.soilRawWet  = (float)val;
    else if (!strcmp(t, "tank_empty")) n.tankEmptyCm = (float)val;
    else                               n.tankFullCm  = (float)val;

    const char* err = nullptr;
    if (!n.validate(&err)) return nack(out, cap, hasId, id, cmd, err);
    S = n;
    ctx.settingsChanged = true;
    ctx.wantConfig = true;
    ctx.wantTelemetry = true;
    return okack(out, cap, hasId, id, cmd);
  }

  // ------------------------------------------------------------- set_remote
  if (!strcmp(cmd, "set_remote")) {
    if (!ctx.remote) return nack(out, cap, hasId, id, cmd, "unknown_command");
    RemoteConfig n = *ctx.remote;
    bool bad = false;
    JsonVariant en = doc["enabled"];
    if (!en.isNull()) { if (en.is<bool>()) n.enabled = en.as<bool>(); else bad = true; }
    JsonVariant tl = doc["mqtt_tls"];
    if (!tl.isNull()) { if (tl.is<bool>()) n.mqttTls = tl.as<bool>(); else bad = true; }

    double port;
    const int rp = readNumber(doc, "mqtt_port", 1, 65535, &port);
    if (rp < 0) bad = true; else if (rp > 0) n.mqttPort = (uint16_t)lround(port);

    if (readString(doc, "wifi_ssid",     n.ssid,     sizeof n.ssid)     < 0) bad = true;
    if (readString(doc, "wifi_password", n.wifiPass, sizeof n.wifiPass) < 0) bad = true;
    if (readString(doc, "mqtt_host",     n.mqttHost, sizeof n.mqttHost) < 0) bad = true;
    if (readString(doc, "mqtt_user",     n.mqttUser, sizeof n.mqttUser) < 0) bad = true;
    if (readString(doc, "mqtt_password", n.mqttPass, sizeof n.mqttPass) < 0) bad = true;
    // device_id é gerado pelo ESP32 e não pode ser alterado por comando.
    if (!doc["device_id"].isNull()) bad = true;
    if (bad) return nack(out, cap, hasId, id, cmd, "invalid_value");

    const char* err = nullptr;
    if (!n.validate(&err)) return nack(out, cap, hasId, id, cmd, err);
    *ctx.remote = n;
    ctx.remoteChanged = true;
    ctx.wantRemote = true;
    return okack(out, cap, hasId, id, cmd);
  }

  if (!strcmp(cmd, "get_remote")) {
    if (!ctx.remote) return nack(out, cap, hasId, id, cmd, "unknown_command");
    ctx.wantRemote = true;
    return okack(out, cap, hasId, id, cmd);
  }

  // ------------------------------------------------------------ simples
  if (!strcmp(cmd, "get_config"))   { ctx.wantConfig = true;    return okack(out, cap, hasId, id, cmd); }
  if (!strcmp(cmd, "get_status"))   { ctx.wantTelemetry = true; return okack(out, cap, hasId, id, cmd); }
  if (!strcmp(cmd, "reset_faults")) {
    C.clearFaults();
    if (ctx.refill) ctx.refill->clearFaults();
    ctx.wantTelemetry = true;
    return okack(out, cap, hasId, id, cmd);
  }

  return nack(out, cap, hasId, id, cmd, "unknown_command");
}
