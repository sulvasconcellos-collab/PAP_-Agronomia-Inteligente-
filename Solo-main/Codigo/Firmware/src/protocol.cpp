#include "protocol.h"

#include <ArduinoJson.h>
#include <math.h>

namespace {

size_t finish(JsonDocument& doc, char* out, size_t cap) {
  if (doc.overflowed()) return 0;
  const size_t need = measureJson(doc);
  if (need + 2 > cap) return 0;
  serializeJson(doc, out, cap);
  out[need] = '\n';
  out[need + 1] = '\0';
  return need + 1;
}

float round1(float v) { return roundf(v * 10.0f) / 10.0f; }

void putPct(JsonDocument& doc, const char* key, bool valid, float v) {
  if (valid && isfinite(v)) doc[key] = (int)lroundf(v);
  else                      doc[key] = nullptr;
}

}

size_t buildTelemetry(char* out, size_t cap, const TelemetryData& t) {
  JsonDocument doc;
  doc["type"] = "telemetry";
  doc["seq"] = t.seq;
  doc["uptime_s"] = t.uptimeS;

  putPct(doc, "soil_humidity", t.soilValid, t.soilPct);
  if (t.soilValid) doc["soil_raw"] = (int)lroundf(t.soilRaw); else doc["soil_raw"] = nullptr;

  if (t.tempValid) doc["temperature"] = round1(t.tempC); else doc["temperature"] = nullptr;
  putPct(doc, "air_humidity", t.airValid, t.airHumPct);

  putPct(doc, "water_level", t.waterValid, t.waterPct);
  if (t.distValid) doc["water_distance_cm"] = round1(t.waterDistCm); else doc["water_distance_cm"] = nullptr;

  doc["pump_status"] = t.pumpOn;
  doc["pump_manual"] = t.pumpOn && t.pumpManual;
  doc["pump_remaining_s"] = t.pumpRemainingS;
  doc["cooldown_remaining_s"] = t.cooldownRemainingS;
  doc["automatic_mode"] = t.automaticMode;
  doc["connection_status"] = true;

  doc["pump_block"] = t.pumpBlock;
  doc["fault"] = t.fault;

  // Reabastecimento (bomba 2) e boia da caixa da chuva
  doc["refill_status"] = t.refillOn;
  doc["refill_manual"] = t.refillOn && t.refillManual;
  doc["refill_remaining_s"] = t.refillRemainingS;
  doc["refill_auto"] = t.refillAuto;
  doc["rain_water"] = t.rainWater;
  doc["refill_block"] = t.refillBlock;
  doc["refill_fault"] = t.refillFault;

  // Seguidor solar
  doc["sun_angle"] = t.sunAngle;
  putPct(doc, "sun_light", t.sunValid, t.sunLightPct);
  putPct(doc, "sun_left", t.sunValid, t.sunLeftPct);
  putPct(doc, "sun_right", t.sunValid, t.sunRightPct);
  doc["tracker_auto"] = t.trackerAuto;
  doc["sun_state"] = t.sunState;
  return finish(doc, out, cap);
}

size_t buildConfig(char* out, size_t cap, const Settings& s) {
  JsonDocument doc;
  doc["type"] = "config";
  doc["soil_dry_pct"] = s.soilDryPct;
  doc["soil_target_pct"] = s.soilTargetPct;
  doc["water_low_pct"] = s.waterLowPct;
  doc["water_block_pct"] = s.waterBlockPct;
  doc["max_run_s"] = s.maxRunS;
  doc["manual_run_s"] = s.manualRunS;
  doc["cooldown_s"] = s.cooldownS;
  doc["soil_raw_dry"] = (int)lroundf(s.soilRawDry);
  doc["soil_raw_wet"] = (int)lroundf(s.soilRawWet);
  doc["tank_empty_cm"] = round1(s.tankEmptyCm);
  doc["tank_full_cm"] = round1(s.tankFullCm);
  doc["automatic_mode"] = s.automaticMode;
  doc["refill_start_pct"] = s.refillStartPct;
  doc["refill_stop_pct"] = s.refillStopPct;
  doc["refill_max_run_s"] = s.refillMaxRunS;
  doc["refill_auto"] = s.refillAuto;
  doc["tracker_auto"] = s.trackerAuto;
  doc["tracker_min_deg"] = s.trackerMinDeg;
  doc["tracker_max_deg"] = s.trackerMaxDeg;
  doc["tracker_deadband_pct"] = s.trackerDeadbandPct;
  doc["tracker_invert"] = s.trackerInvert;
  return finish(doc, out, cap);
}

size_t buildAck(char* out, size_t cap, bool hasId, int32_t id, const char* command,
                bool ok, const char* error) {
  JsonDocument doc;
  doc["type"] = "ack";
  if (hasId) doc["id"] = id; else doc["id"] = nullptr;
  doc["command"] = command ? command : "";
  doc["ok"] = ok;
  if (!ok) doc["error"] = error ? error : "error";
  return finish(doc, out, cap);
}

size_t buildEvent(char* out, size_t cap, const char* event, bool manual, const char* reason) {
  JsonDocument doc;
  doc["type"] = "event";
  doc["event"] = event;
  doc["manual"] = manual;
  if (reason) doc["reason"] = reason;
  return finish(doc, out, cap);
}

size_t buildRemoteInfo(char* out, size_t cap, const RemoteConfig& c, const RemoteStatus& st) {
  JsonDocument doc;
  doc["type"] = "remote";
  doc["enabled"] = c.enabled;
  doc["wifi_ssid"] = c.ssid;
  doc["has_wifi_password"] = c.wifiPass[0] != '\0';
  doc["mqtt_host"] = c.mqttHost;
  doc["mqtt_port"] = c.mqttPort;
  doc["mqtt_tls"] = c.mqttTls;
  doc["mqtt_user"] = c.mqttUser;
  doc["has_mqtt_password"] = c.mqttPass[0] != '\0';
  doc["device_id"] = c.deviceId;
  doc["wifi_connected"] = st.wifiConnected;
  if (st.wifiConnected) doc["wifi_rssi"] = st.rssi; else doc["wifi_rssi"] = nullptr;
  doc["ip"] = st.wifiConnected ? st.ip : "";
  doc["mqtt_connected"] = st.mqttConnected;
  return finish(doc, out, cap);
}
