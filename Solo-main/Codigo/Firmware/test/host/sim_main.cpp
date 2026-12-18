#include <math.h>
#include <stdio.h>
#include <string.h>
#include <iostream>
#include <string>

#include "../../src/command_handler.h"
#include "../../src/config.h"
#include "../../src/logic.h"
#include "../../src/protocol.h"

static Settings g_s = Settings::defaults();
static RemoteConfig g_rc = [] { RemoteConfig c = RemoteConfig::defaults(); strcpy(c.deviceId, "0123456789abcdef"); return c; }();
static RemoteStatus g_rs;
static IrrigationController g_c;
static RefillController g_rf;
static SunTracker g_tk;
static bool  g_rain = true;
static float g_sunDeg = 90, g_light = 60;
static uint32_t g_now = 0;
static bool g_physics = false;

// sensores simulados (valores "físicos")
static bool  g_soilOk = true, g_waterOk = true, g_tempOk = true, g_airOk = true;
static float g_soilPct = 50, g_waterPct = 80, g_temp = 24, g_air = 60;

static float rawFromPct(float pct) { return g_s.soilRawDry + (g_s.soilRawWet - g_s.soilRawDry) * pct / 100.0f; }
static float distFromPct(float pct) { return g_s.tankEmptyCm - (g_s.tankEmptyCm - g_s.tankFullCm) * pct / 100.0f; }

static SensorInputs inputs() {
  SensorInputs in;
  in.soilValid = g_soilOk;
  in.soilPct = g_soilOk ? soilRawToPercent(rawFromPct(g_soilPct), g_s.soilRawDry, g_s.soilRawWet) : 0;
  in.waterValid = g_waterOk;
  in.waterPct = g_waterOk ? distanceToLevelPercent(distFromPct(g_waterPct), g_s.tankEmptyCm, g_s.tankFullCm) : 0;
  in.rainHasWater = g_rain;
  return in;
}

// 2 LDR que "olham" 25° para cada lado do eixo (mesmo modelo dos testes de host do seguidor)
static float ldrResp(float deg) { const float c = cosf(deg * 3.14159265f / 180.0f); return c > 0.0f ? c : 0.0f; }
static TrackerInputs ldrInputs() {
  TrackerInputs t;
  const float a = (float)g_tk.angle();
  t.valid = true;
  t.leftPct  = fminf(100.0f, g_light * ldrResp(g_sunDeg - (a - 25.0f)));
  t.rightPct = fminf(100.0f, g_light * ldrResp(g_sunDeg - (a + 25.0f)));
  return t;
}

static void printTelemetry() {
  static uint32_t seq = 0;
  const SensorInputs in = inputs();
  TelemetryData t;
  t.seq = ++seq; t.uptimeS = g_now / 1000;
  t.soilValid = g_soilOk; t.soilPct = in.soilPct; t.soilRaw = rawFromPct(g_soilPct);
  t.tempValid = g_tempOk; t.tempC = g_temp;
  t.airValid = g_airOk;   t.airHumPct = g_air;
  t.waterValid = g_waterOk; t.waterPct = in.waterPct; t.distValid = g_waterOk; t.waterDistCm = distFromPct(g_waterPct);
  t.pumpOn = g_c.pumpOn(); t.pumpManual = g_c.runIsManual();
  t.pumpRemainingS = g_c.remainingS(g_now); t.cooldownRemainingS = g_c.cooldownRemainingS(g_now);
  t.automaticMode = g_s.automaticMode;
  t.pumpBlock = g_c.blockReason(in); t.fault = faultName(g_c.fault());
  t.refillOn = g_rf.on(); t.refillManual = g_rf.runIsManual(); t.refillRemainingS = g_rf.remainingS(g_now);
  t.refillAuto = g_s.refillAuto; t.rainWater = g_rain;
  t.refillBlock = g_rf.blockReason(in); t.refillFault = refillFaultName(g_rf.fault());
  t.sunValid = g_tk.haveLight(); t.sunAngle = g_tk.angle(); t.sunLightPct = g_tk.lightPct();
  t.sunLeftPct = g_tk.leftPct(); t.sunRightPct = g_tk.rightPct();
  t.trackerAuto = g_s.trackerAuto; t.sunState = trackerStateName(g_tk.state());
  char buf[768];
  if (buildTelemetry(buf, sizeof buf, t)) fputs(buf, stdout);
}

static void printRemote() { char b[640]; if (buildRemoteInfo(b, sizeof b, g_rc, g_rs)) fputs(b, stdout); }
static void printConfig() { char b[768]; if (buildConfig(b, sizeof b, g_s)) fputs(b, stdout); }

static void drainEvents() {
  PumpEvent e; char b[160];
  while (g_c.popEvent(&e)) {
    const char* why = e.started ? nullptr : stopReasonName(e.reason);
    if (buildEvent(b, sizeof b, e.started ? "pump_started" : "pump_stopped", e.manual, why)) fputs(b, stdout);
    printTelemetry();
  }
  RefillEvent r;
  while (g_rf.popEvent(&r)) {
    const char* why = r.started ? nullptr : refillStopName(r.reason);
    if (buildEvent(b, sizeof b, r.started ? "refill_started" : "refill_stopped", r.manual, why)) fputs(b, stdout);
    printTelemetry();
  }
}

static void tick(uint32_t ms) {
  for (uint32_t i = 0; i < ms; i += CONTROL_PERIOD_MS) {
    g_now += CONTROL_PERIOD_MS;
    if (g_physics && g_c.pumpOn()) {
      g_soilPct = fminf(100.0f, g_soilPct + 0.1f);
      g_waterPct = fmaxf(0.0f, g_waterPct - 0.02f);
    }
    if (g_physics && g_rf.on()) g_waterPct = fminf(100.0f, g_waterPct + 0.1f);
    g_c.update(g_now, inputs());
    g_rf.update(g_now, inputs());
    g_tk.update(g_now, ldrInputs());
    drainEvents();
  }
}

static bool numArg(const char* v, bool* ok, float* dst) {
  if (!strcmp(v, "none")) { *ok = false; return true; }
  *ok = true; *dst = (float)atof(v); return true;
}

int main() {
  setvbuf(stdout, nullptr, _IOLBF, 0);
  g_c.begin(&g_s, 0);
  g_rf.begin(&g_s, 0);
  g_tk.begin(&g_s, 0);
  std::string line;
  while (std::getline(std::cin, line)) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.empty()) continue;

    if (line[0] == '#') {
      char cmd[32] = {0};
      sscanf(line.c_str(), "#%31s", cmd);
      if (!strcmp(cmd, "set")) {
        char* p = strchr(&line[0], ' ');
        while (p && *p) {
          while (*p == ' ') p++;
          char k[16] = {0}, v[16] = {0};
          if (sscanf(p, "%15[^=]=%15s", k, v) == 2) {
            if      (!strcmp(k, "soil"))  numArg(v, &g_soilOk, &g_soilPct);
            else if (!strcmp(k, "water")) numArg(v, &g_waterOk, &g_waterPct);
            else if (!strcmp(k, "temp"))  numArg(v, &g_tempOk, &g_temp);
            else if (!strcmp(k, "air"))   numArg(v, &g_airOk, &g_air);
            else if (!strcmp(k, "rain"))  g_rain = atoi(v) != 0;
            else if (!strcmp(k, "sun"))   g_sunDeg = (float)atof(v);
            else if (!strcmp(k, "light")) g_light = (float)atof(v);
          }
          p = strchr(p, ' ');
        }
      } else if (!strcmp(cmd, "tick")) {
        tick((uint32_t)atoi(line.c_str() + 5));
      } else if (!strcmp(cmd, "physics")) {
        g_physics = strstr(line.c_str(), "on") != nullptr;
      } else if (!strcmp(cmd, "disconnect")) {
        g_c.onClientDisconnected(g_now);
        drainEvents();
      }
      puts("#ok");
      continue;
    }

    bool local = true;
    if (line.compare(0, 8, "@remote ") == 0) { local = false; line.erase(0, 8); }
    CommandContext ctx;
    ctx.local = local;
    ctx.remote = &g_rc;
    ctx.settings = &g_s; ctx.controller = &g_c; ctx.nowMs = g_now; ctx.inputs = inputs();
    ctx.refill = &g_rf; ctx.tracker = &g_tk;
    ctx.soilRawOk = g_soilOk; ctx.soilRaw = rawFromPct(g_soilPct);
    ctx.distOk = g_waterOk;   ctx.distCm = distFromPct(g_waterPct);
    char out[256];
    size_t n = handleCommand(line.c_str(), ctx, out, sizeof out);
    if (n) fputs(out, stdout);
    if (ctx.wantRemote && local) printRemote();
    if (ctx.wantConfig) printConfig();
    if (ctx.wantTelemetry) printTelemetry();
    drainEvents();
    puts("#ok");
  }
  return 0;
}
