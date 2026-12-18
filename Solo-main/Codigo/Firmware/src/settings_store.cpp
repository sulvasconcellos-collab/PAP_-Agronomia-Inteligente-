#include "settings_store.h"

#include <Preferences.h>
#include <esp_system.h>
#include <stdio.h>
#include <string.h>

static const char* NS = "domotica";
static const uint8_t SCHEMA_VERSION = 1;

bool SettingsStore::load(Settings* out) {
  *out = Settings::defaults();

  Preferences p;
  if (!p.begin(NS, true)) return false;
  if (p.getUChar("ver", 0) != SCHEMA_VERSION) { p.end(); return false; }

  Settings s = Settings::defaults();
  s.soilRawDry    = p.getFloat("sdry", s.soilRawDry);
  s.soilRawWet    = p.getFloat("swet", s.soilRawWet);
  s.tankEmptyCm   = p.getFloat("tmpt", s.tankEmptyCm);
  s.tankFullCm    = p.getFloat("tful", s.tankFullCm);
  s.soilDryPct    = p.getUChar("dry",  s.soilDryPct);
  s.soilTargetPct = p.getUChar("tgt",  s.soilTargetPct);
  s.waterLowPct   = p.getUChar("wlow", s.waterLowPct);
  s.waterBlockPct = p.getUChar("wblk", s.waterBlockPct);
  s.maxRunS       = p.getUShort("maxr", s.maxRunS);
  s.manualRunS    = p.getUShort("manr", s.manualRunS);
  s.cooldownS     = p.getUShort("cool", s.cooldownS);
  s.automaticMode = p.getBool("auto",  s.automaticMode);
  // Chaves novas (reabastecimento e seguidor solar): ausentes numa flash antiga => ficam os padrões.
  s.refillStartPct      = p.getUChar("rfst", s.refillStartPct);
  s.refillStopPct       = p.getUChar("rfsp", s.refillStopPct);
  s.refillMaxRunS       = p.getUShort("rfmr", s.refillMaxRunS);
  s.refillAuto          = p.getBool("rfau",  s.refillAuto);
  s.trackerAuto         = p.getBool("tkau",  s.trackerAuto);
  s.trackerMinDeg       = p.getUChar("tkmn", s.trackerMinDeg);
  s.trackerMaxDeg       = p.getUChar("tkmx", s.trackerMaxDeg);
  s.trackerDeadbandPct  = p.getUChar("tkdb", s.trackerDeadbandPct);
  s.trackerInvert       = p.getBool("tkin",  s.trackerInvert);
  p.end();

  if (!s.validate(nullptr)) return false;
  *out = s;
  return true;
}

bool SettingsStore::save(const Settings& s) {
  Preferences p;
  if (!p.begin(NS, false)) return false;
  p.putUChar("ver", SCHEMA_VERSION);
  p.putFloat("sdry", s.soilRawDry);
  p.putFloat("swet", s.soilRawWet);
  p.putFloat("tmpt", s.tankEmptyCm);
  p.putFloat("tful", s.tankFullCm);
  p.putUChar("dry",  s.soilDryPct);
  p.putUChar("tgt",  s.soilTargetPct);
  p.putUChar("wlow", s.waterLowPct);
  p.putUChar("wblk", s.waterBlockPct);
  p.putUShort("maxr", s.maxRunS);
  p.putUShort("manr", s.manualRunS);
  p.putUShort("cool", s.cooldownS);
  p.putBool("auto",  s.automaticMode);
  p.putUChar("rfst", s.refillStartPct);
  p.putUChar("rfsp", s.refillStopPct);
  p.putUShort("rfmr", s.refillMaxRunS);
  p.putBool("rfau",  s.refillAuto);
  p.putBool("tkau",  s.trackerAuto);
  p.putUChar("tkmn", s.trackerMinDeg);
  p.putUChar("tkmx", s.trackerMaxDeg);
  p.putUChar("tkdb", s.trackerDeadbandPct);
  p.putBool("tkin",  s.trackerInvert);
  p.end();
  return true;
}

static const char* NS_REMOTE = "dom_remote";
static const uint8_t REMOTE_SCHEMA_VERSION = 1;

static void makeDeviceId(char out[17]) {
  const uint32_t a = esp_random(), b = esp_random();
  snprintf(out, 17, "%08x%08x", (unsigned)a, (unsigned)b);
}

static void getStr(Preferences& p, const char* key, char* dst, size_t cap) {
  dst[0] = '\0';
  p.getString(key, dst, cap);
  dst[cap - 1] = '\0';
}

bool SettingsStore::loadRemote(RemoteConfig* out) {
  *out = RemoteConfig::defaults();
  bool loaded = false;

  Preferences p;
  if (p.begin(NS_REMOTE, true)) {
    if (p.getUChar("rver", 0) == REMOTE_SCHEMA_VERSION) {
      RemoteConfig c = RemoteConfig::defaults();
      c.enabled  = p.getBool("r_en", false);
      c.mqttPort = p.getUShort("r_port", c.mqttPort);
      c.mqttTls  = p.getBool("r_tls", c.mqttTls);
      getStr(p, "r_ssid", c.ssid,     sizeof c.ssid);
      getStr(p, "r_wpw",  c.wifiPass, sizeof c.wifiPass);
      getStr(p, "r_host", c.mqttHost, sizeof c.mqttHost);
      getStr(p, "r_user", c.mqttUser, sizeof c.mqttUser);
      getStr(p, "r_mpw",  c.mqttPass, sizeof c.mqttPass);
      getStr(p, "r_id",   c.deviceId, sizeof c.deviceId);
      if (c.validate(nullptr)) { *out = c; loaded = true; }
      else {
        RemoteConfig d = RemoteConfig::defaults();
        strncpy(d.deviceId, c.deviceId, sizeof d.deviceId - 1);
        if (d.validate(nullptr)) *out = d;
      }
    }
    p.end();
  }

  if (out->deviceId[0] == '\0') {
    makeDeviceId(out->deviceId);
    saveRemote(*out);
  }
  return loaded;
}

bool SettingsStore::saveRemote(const RemoteConfig& c) {
  Preferences p;
  if (!p.begin(NS_REMOTE, false)) return false;
  p.putUChar("rver", REMOTE_SCHEMA_VERSION);
  p.putBool("r_en", c.enabled);
  p.putUShort("r_port", c.mqttPort);
  p.putBool("r_tls", c.mqttTls);
  p.putString("r_ssid", c.ssid);
  p.putString("r_wpw", c.wifiPass);
  p.putString("r_host", c.mqttHost);
  p.putString("r_user", c.mqttUser);
  p.putString("r_mpw", c.mqttPass);
  p.putString("r_id", c.deviceId);
  p.end();
  return true;
}
