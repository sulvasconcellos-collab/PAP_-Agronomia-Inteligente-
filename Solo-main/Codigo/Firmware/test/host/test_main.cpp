#include <ArduinoJson.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <string>

#include "../../src/command_handler.h"
#include "../../src/config.h"
#include "../../src/logic.h"
#include "../../src/protocol.h"

static int g_pass = 0, g_fail = 0;
static const char* g_test = "";

#define CHECK(cond)                                                              \
  do {                                                                           \
    if (cond) g_pass++;                                                          \
    else { g_fail++; printf("  FALHA [%s] %s:%d  %s\n", g_test, __FILE__, __LINE__, #cond); } \
  } while (0)
#define CHECK_NEAR(a, b, eps) CHECK(fabsf((float)(a) - (float)(b)) <= (eps))
#define TEST(name) static void name(); static struct Reg_##name { Reg_##name() { add(#name, name); } } reg_##name; static void name()

typedef void (*TestFn)();
struct Entry { const char* n; TestFn f; };
static Entry g_tests[256];
static int g_n = 0;
static void add(const char* n, TestFn f) { g_tests[g_n++] = {n, f}; }

struct Sim {
  Settings s = Settings::defaults();
  IrrigationController c;
  SensorInputs in;
  uint32_t t = 0;

  Sim() {
    in.soilValid = true;  in.soilPct = 50;
    in.waterValid = true; in.waterPct = 80;
    c.begin(&s, 0);
  }
  void step(uint32_t ms) {
    for (uint32_t i = 0; i < ms; i += CONTROL_PERIOD_MS) { t += CONTROL_PERIOD_MS; c.update(t, in); }
  }
  void pastBoot() { step(BOOT_GRACE_MS + 200); }
  bool lastStop(StopReason* r) {
    PumpEvent e; bool found = false;
    while (c.popEvent(&e)) if (!e.started) { *r = e.reason; found = true; }
    return found;
  }
};

TEST(soil_conversion_normal_direction) {
  CHECK_NEAR(soilRawToPercent(3200, 3200, 1400), 0, 0.01);
  CHECK_NEAR(soilRawToPercent(1400, 3200, 1400), 100, 0.01);
  CHECK_NEAR(soilRawToPercent(2300, 3200, 1400), 50, 0.01);
  CHECK_NEAR(soilRawToPercent(4000, 3200, 1400), 0, 0.01);
  CHECK_NEAR(soilRawToPercent(500, 3200, 1400), 100, 0.01);
}
TEST(soil_conversion_inverted_sensor) {
  CHECK_NEAR(soilRawToPercent(1000, 1000, 3000), 0, 0.01);
  CHECK_NEAR(soilRawToPercent(3000, 1000, 3000), 100, 0.01);
  CHECK_NEAR(soilRawToPercent(2000, 1000, 3000), 50, 0.01);
}
TEST(soil_raw_validity) {
  CHECK(!soilRawValid(0));
  CHECK(!soilRawValid(SOIL_RAW_MIN_VALID - 1));
  CHECK(soilRawValid(SOIL_RAW_MIN_VALID));
  CHECK(soilRawValid(2000));
  CHECK(soilRawValid(SOIL_RAW_MAX_VALID));
#if SOIL_SENSOR_RESISTIVE
  CHECK(soilRawValid(4095));
#else
  CHECK(!soilRawValid(4095));
#endif
  CHECK(!soilRawValid(NAN));
}
TEST(tank_level_conversion) {
  CHECK_NEAR(distanceToLevelPercent(20, 20, 4), 0, 0.01);
  CHECK_NEAR(distanceToLevelPercent(4, 20, 4), 100, 0.01);
  CHECK_NEAR(distanceToLevelPercent(12, 20, 4), 50, 0.01);
  CHECK_NEAR(distanceToLevelPercent(2, 20, 4), 100, 0.01);
  CHECK_NEAR(distanceToLevelPercent(25, 20, 4), 0, 0.01);
}
TEST(echo_to_cm_with_temperature) {
  // 20 °C: 343,4 m/s -> 1166 µs de eco = ~20 cm
  CHECK_NEAR(echoToCm(1166, 20.0f), 20.0f, 0.1f);
  CHECK_NEAR(echoToCm(1166, NAN), 20.0f, 0.1f);
  CHECK(echoToCm(1166, 0.0f) < echoToCm(1166, 35.0f));
}
TEST(median_helper) {
  float a[5] = {5, 1, 4, 2, 3};
  CHECK_NEAR(medianOf(a, 5), 3, 0.001);
  CHECK_NEAR(a[0], 5, 0.001);
  float b[4] = {10, 2, 4, 8};
  CHECK_NEAR(medianOf(b, 4), 6, 0.001);
  float o[5] = {20, 20.1f, 20.0f, 150, 19.9f};
  CHECK_NEAR(medianOf(o, 5), 20.0f, 0.15f);
  CHECK(isnan(medianOf(a, 0)));
}
TEST(settings_validation) {
  const char* e = nullptr;
  Settings s = Settings::defaults();
  CHECK(s.validate(&e));
  s = Settings::defaults(); s.soilRawDry = 2000; s.soilRawWet = 1900;
  CHECK(!s.validate(&e) && !strcmp(e, "soil_calibration_too_close"));
  s = Settings::defaults(); s.soilDryPct = 70;
  CHECK(!s.validate(&e) && !strcmp(e, "invalid_soil_thresholds"));
  s = Settings::defaults(); s.waterBlockPct = 30;
  CHECK(!s.validate(&e) && !strcmp(e, "invalid_water_thresholds"));
  s = Settings::defaults(); s.tankEmptyCm = 5; s.tankFullCm = 4;
  CHECK(!s.validate(&e) && !strcmp(e, "tank_calibration_invalid"));
  s = Settings::defaults(); s.maxRunS = 400;
  CHECK(!s.validate(&e) && !strcmp(e, "invalid_max_run"));
  s = Settings::defaults(); s.manualRunS = s.maxRunS + 1;
  CHECK(!s.validate(&e) && !strcmp(e, "invalid_manual_run"));
  s = Settings::defaults(); s.soilRawDry = NAN;
  CHECK(!s.validate(&e));
}

TEST(auto_does_not_start_during_boot_grace) {
  Sim m; m.in.soilPct = 10;
  m.step(BOOT_GRACE_MS - 500);
  CHECK(!m.c.pumpOn());
  m.step(1000);
  CHECK(m.c.pumpOn());
}
TEST(auto_starts_when_dry_and_stops_at_target) {
  Sim m; m.in.soilPct = 20; m.pastBoot();
  CHECK(m.c.pumpOn());
  CHECK(!m.c.runIsManual());
  m.in.soilPct = 59; m.step(500);
  CHECK(m.c.pumpOn());
  m.in.soilPct = 60; m.step(200);
  CHECK(!m.c.pumpOn());
  StopReason r = StopReason::None;
  CHECK(m.lastStop(&r) && r == StopReason::TargetReached);
}
TEST(auto_does_not_start_when_soil_ok) {
  Sim m; m.in.soilPct = 35;
  m.pastBoot();
  CHECK(!m.c.pumpOn());
}
TEST(auto_stops_on_timeout) {
  Sim m; m.in.soilPct = 10; m.pastBoot();
  CHECK(m.c.pumpOn());
  m.step(m.s.maxRunS * 1000UL - 500);
  CHECK(m.c.pumpOn());
  m.step(1000);
  CHECK(!m.c.pumpOn());
  StopReason r = StopReason::None;
  CHECK(m.lastStop(&r) && r == StopReason::Timeout);
}
TEST(auto_respects_cooldown) {
  Sim m; m.in.soilPct = 10; m.pastBoot();
  m.step(m.s.maxRunS * 1000UL + 500);
  CHECK(!m.c.pumpOn());
  m.in.soilPct = 18;
  m.step(60 * 1000UL);
  CHECK(!m.c.pumpOn());
  CHECK(m.c.cooldownRemainingS(m.t) > 0);
  m.step(m.s.cooldownS * 1000UL - 60 * 1000UL - 1000UL);
  CHECK(!m.c.pumpOn());
  m.step(2000);
  CHECK(m.c.pumpOn());
}
TEST(auto_disabled_in_manual_mode) {
  Sim m; m.s.automaticMode = false; m.in.soilPct = 5; m.pastBoot();
  m.step(5000);
  CHECK(!m.c.pumpOn());
}
TEST(auto_blocked_without_valid_sensors) {
  Sim m; m.in.soilPct = 5; m.in.soilValid = false; m.pastBoot();
  CHECK(!m.c.pumpOn());
  m.in.soilValid = true; m.in.waterValid = false; m.step(500);
  CHECK(!m.c.pumpOn());
  m.in.waterValid = true; m.step(500);
  CHECK(m.c.pumpOn());
}
TEST(auto_stops_if_soil_sensor_fails_mid_run) {
  Sim m; m.in.soilPct = 10; m.pastBoot();
  CHECK(m.c.pumpOn());
  m.in.soilValid = false; m.step(200);
  CHECK(!m.c.pumpOn());
  StopReason r = StopReason::None;
  CHECK(m.lastStop(&r) && r == StopReason::SoilSensorFault);
}

TEST(reservoir_empty_blocks_auto) {
  Sim m; m.in.soilPct = 5; m.in.waterPct = 8; m.pastBoot();
  CHECK(!m.c.pumpOn());
  CHECK(m.c.tankLockout());
  CHECK(!strcmp(m.c.blockReason(m.in), "reservoir_empty"));
}
TEST(block_reason_reflects_level_even_before_next_control_cycle) {
  Sim m; m.in.waterPct = 5;
  CHECK(!strcmp(m.c.blockReason(m.in), "reservoir_empty"));
  m.in.waterPct = 60;
  CHECK(!strcmp(m.c.blockReason(m.in), "none"));
}
TEST(reservoir_limit_is_inclusive) {
  Sim m; m.in.soilPct = 5; m.in.waterPct = m.s.waterBlockPct; m.pastBoot();
  CHECK(!m.c.pumpOn());
  Sim k; k.in.soilPct = 5; k.in.waterPct = k.s.waterBlockPct + 1; k.pastBoot();
  CHECK(k.c.pumpOn());
}
TEST(reservoir_lockout_has_hysteresis) {
  Sim m; m.in.soilPct = 5; m.in.waterPct = 5; m.pastBoot();
  CHECK(m.c.tankLockout());
  m.in.waterPct = 20; m.step(500);
  CHECK(m.c.tankLockout());
  CHECK(!m.c.pumpOn());
  m.in.waterPct = 26; m.step(500);
  CHECK(!m.c.tankLockout());
  CHECK(m.c.pumpOn());
}
TEST(water_drop_during_run_stops_pump) {
  Sim m; m.in.soilPct = 10; m.pastBoot();
  CHECK(m.c.pumpOn());
  m.in.waterPct = 9; m.step(200);
  CHECK(!m.c.pumpOn());
  StopReason r = StopReason::None;
  CHECK(m.lastStop(&r) && r == StopReason::ReservoirEmpty);
}
TEST(water_sensor_failure_stops_pump) {
  Sim m; m.in.soilPct = 10; m.pastBoot();
  CHECK(m.c.pumpOn());
  m.in.waterValid = false; m.step(200);
  CHECK(!m.c.pumpOn());
  StopReason r = StopReason::None;
  CHECK(m.lastStop(&r) && r == StopReason::WaterSensorFault);
  CHECK(!strcmp(m.c.blockReason(m.in), "reservoir_sensor"));
}

TEST(manual_start_default_duration_and_timeout) {
  Sim m;
  CHECK(m.c.requestManualStart(m.t, m.in, 0) == StartError::None);
  CHECK(m.c.pumpOn() && m.c.runIsManual());
  CHECK(m.c.remainingS(m.t) == m.s.manualRunS);
  m.step(m.s.manualRunS * 1000UL + 200);
  CHECK(!m.c.pumpOn());
  StopReason r = StopReason::None;
  CHECK(m.lastStop(&r) && r == StopReason::Timeout);
}
TEST(manual_duration_is_clamped_to_max_run) {
  Sim m;
  CHECK(m.c.requestManualStart(m.t, m.in, 5000) == StartError::None);
  CHECK(m.c.remainingS(m.t) == m.s.maxRunS);
}
TEST(manual_cannot_bypass_reservoir_protection) {
  Sim m; m.in.waterPct = 10;
  CHECK(m.c.requestManualStart(m.t, m.in, 10) == StartError::ReservoirEmpty);
  CHECK(!m.c.pumpOn());
  m.in.waterPct = 0;
  CHECK(m.c.requestManualStart(m.t, m.in, 10) == StartError::ReservoirEmpty);
  m.in.waterValid = false;
  CHECK(m.c.requestManualStart(m.t, m.in, 10) == StartError::WaterSensorFault);
  CHECK(!m.c.pumpOn());
}
TEST(manual_respects_lockout_until_refill) {
  Sim m; m.in.waterPct = 5; m.step(200);
  m.in.waterPct = 20;
  CHECK(m.c.requestManualStart(m.t, m.in, 10) == StartError::ReservoirEmpty);
  m.in.waterPct = 40; m.step(200);
  CHECK(m.c.requestManualStart(m.t, m.in, 10) == StartError::None);
}
TEST(manual_works_without_soil_sensor_but_stops_on_timeout) {
  Sim m; m.in.soilValid = false;
  CHECK(m.c.requestManualStart(m.t, m.in, 6) == StartError::None);
  m.step(3000);
  CHECK(m.c.pumpOn());
  m.step(4000);
  CHECK(!m.c.pumpOn());
}
TEST(manual_not_stopped_by_target_humidity) {
  Sim m; m.in.soilPct = 90;
  CHECK(m.c.requestManualStart(m.t, m.in, 10) == StartError::None);
  m.step(3000);
  CHECK(m.c.pumpOn());
}
TEST(manual_stop_command_and_anti_repeat) {
  Sim m;
  CHECK(m.c.requestManualStart(m.t, m.in, 10) == StartError::None);
  m.step(1000);
  m.c.requestStop(m.t);
  CHECK(!m.c.pumpOn());
  CHECK(m.c.requestManualStart(m.t, m.in, 10) == StartError::TooSoon);
  m.step(MIN_OFF_BETWEEN_RUNS_MS + 200);
  CHECK(m.c.requestManualStart(m.t, m.in, 10) == StartError::None);
}
TEST(manual_already_on) {
  Sim m;
  CHECK(m.c.requestManualStart(m.t, m.in, 10) == StartError::None);
  CHECK(m.c.requestManualStart(m.t, m.in, 10) == StartError::AlreadyOn);
}
TEST(manual_run_stops_when_client_disconnects_but_auto_run_continues) {
  Sim m;
  m.c.requestManualStart(m.t, m.in, 20);
  m.c.onClientDisconnected(m.t);
  CHECK(!m.c.pumpOn());
  StopReason r = StopReason::None;
  CHECK(m.lastStop(&r) && r == StopReason::ClientDisconnected);

  Sim a; a.in.soilPct = 10; a.pastBoot();
  CHECK(a.c.pumpOn() && !a.c.runIsManual());
  a.c.onClientDisconnected(a.t);
  CHECK(a.c.pumpOn());
}
TEST(events_are_emitted_in_order) {
  Sim m;
  m.c.requestManualStart(m.t, m.in, 10);
  m.c.requestStop(m.t);
  PumpEvent e;
  CHECK(m.c.popEvent(&e) && e.started && e.manual);
  CHECK(m.c.popEvent(&e) && !e.started && e.reason == StopReason::User);
  CHECK(!m.c.popEvent(&e));
}

TEST(ineffective_irrigation_latches_fault) {
  Sim m; m.in.soilPct = 20; m.pastBoot();
  int cycles = 0;
  for (int i = 0; i < 6 && m.c.fault() == FaultCode::None; i++) {
    if (m.c.pumpOn()) cycles++;
    m.step(m.s.maxRunS * 1000UL + 500);
    m.step(m.s.cooldownS * 1000UL + 500);
  }
  CHECK(m.c.fault() == FaultCode::IrrigationIneffective);
  CHECK(cycles == INEFFECTIVE_MAX_CYCLES);
  CHECK(!m.c.pumpOn());
  CHECK(!strcmp(m.c.blockReason(m.in), "pump_fault"));
  CHECK(m.c.requestManualStart(m.t, m.in, 5) == StartError::PumpFault);
  m.c.clearFaults();
  CHECK(m.c.requestManualStart(m.t, m.in, 5) == StartError::None);
}
TEST(effective_irrigation_does_not_latch_fault) {
  Sim m; m.in.soilPct = 10; m.pastBoot();
  for (int i = 0; i < 6; i++) {
    m.step(m.s.maxRunS * 1000UL + 500);
    m.in.soilPct -= 0;
    m.in.soilPct = 10 + i * 4 > 30 ? 30 : 10 + i * 4;
    m.step(m.s.cooldownS * 1000UL + 500);
  }
  CHECK(m.c.fault() == FaultCode::None);
}
TEST(pump_driver_fault_stops_and_blocks) {
  Sim m;
  m.c.requestManualStart(m.t, m.in, 20);
  m.c.reportPumpDriverFault(m.t);
  CHECK(!m.c.pumpOn());
  CHECK(m.c.fault() == FaultCode::PumpDriver);
  CHECK(m.c.requestManualStart(m.t + 10000, m.in, 5) == StartError::PumpFault);
}
TEST(millis_rollover_is_safe) {
  Sim m; m.in.soilPct = 10;
  m.t = 0xFFFFFFFFUL - 5000UL;
  m.c.begin(&m.s, m.t - BOOT_GRACE_MS - 1000);
  m.step(500);
  CHECK(m.c.pumpOn());
  m.step(m.s.maxRunS * 1000UL + 500);
  CHECK(!m.c.pumpOn());
}

static TelemetryData sampleTelemetry() {
  TelemetryData t;
  t.seq = 42; t.uptimeS = 1234;
  t.soilValid = true; t.soilPct = 65.4f; t.soilRaw = 2023;
  t.tempValid = true; t.tempC = 24.04f;
  t.airValid = true;  t.airHumPct = 68.2f;
  t.waterValid = true; t.waterPct = 74.6f; t.distValid = true; t.waterDistCm = 8.46f;
  t.pumpOn = false; t.automaticMode = true;
  return t;
}

TEST(telemetry_matches_documented_format) {
  char buf[768];
  size_t n = buildTelemetry(buf, sizeof buf, sampleTelemetry());
  CHECK(n > 0 && buf[n - 1] == '\n');
  CHECK(strchr(buf, '\n') == buf + n - 1);
  CHECK(n < 640);
  JsonDocument d;
  CHECK(deserializeJson(d, buf) == DeserializationError::Ok);
  CHECK(!strcmp(d["type"] | "", "telemetry"));
  CHECK(d["soil_humidity"].as<int>() == 65);
  CHECK(d["air_humidity"].as<int>() == 68);
  CHECK(d["water_level"].as<int>() == 75);
  CHECK_NEAR(d["temperature"].as<float>(), 24.0f, 0.01f);
  CHECK(d["pump_status"].as<bool>() == false);
  CHECK(d["automatic_mode"].as<bool>() == true);
  CHECK(d["connection_status"].as<bool>() == true);
  CHECK_NEAR(d["water_distance_cm"].as<float>(), 8.5f, 0.01f);
  printf("  (exemplo) %s", buf);
}
TEST(telemetry_uses_null_for_invalid_sensors) {
  TelemetryData t = sampleTelemetry();
  t.soilValid = false; t.tempValid = false; t.airValid = false; t.waterValid = false; t.distValid = false;
  char buf[768];
  CHECK(buildTelemetry(buf, sizeof buf, t) > 0);
  JsonDocument d; deserializeJson(d, buf);
  CHECK(d["soil_humidity"].isNull());
  CHECK(d["soil_raw"].isNull());
  CHECK(d["temperature"].isNull());
  CHECK(d["air_humidity"].isNull());
  CHECK(d["water_level"].isNull());
  CHECK(d["water_distance_cm"].isNull());
  CHECK(strstr(buf, "null") != nullptr);
}
TEST(telemetry_buffer_too_small_returns_zero) {
  char tiny[40];
  CHECK(buildTelemetry(tiny, sizeof tiny, sampleTelemetry()) == 0);
}
TEST(config_message_roundtrip) {
  Settings s = Settings::defaults();
  char buf[768];
  CHECK(buildConfig(buf, sizeof buf, s) > 0);
  JsonDocument d; deserializeJson(d, buf);
  CHECK(!strcmp(d["type"] | "", "config"));
  CHECK(d["soil_dry_pct"].as<int>() == DEFAULT_SOIL_DRY_PCT);
  CHECK(d["soil_raw_dry"].as<int>() == DEFAULT_SOIL_RAW_DRY);
  CHECK_NEAR(d["tank_empty_cm"].as<float>(), DEFAULT_TANK_EMPTY_CM, 0.01f);
}

struct Cmd {
  Sim sim;
  RemoteConfig rc = RemoteConfig::defaults();
  RefillController rf;
  SunTracker tk;
  CommandContext ctx;
  char out[256];
  Cmd() {
    strcpy(rc.deviceId, "0123456789abcdef");
    rf.begin(&sim.s, 0);
    tk.begin(&sim.s, 0);
    ctx.refill = &rf;
    ctx.tracker = &tk;
    ctx.remote = &rc;
    ctx.local = true;
    ctx.settings = &sim.s; ctx.controller = &sim.c; ctx.inputs = sim.in; ctx.nowMs = sim.t;
    ctx.soilRawOk = true; ctx.soilRaw = 2100; ctx.distOk = true; ctx.distCm = 12.0f;
  }
  JsonDocument run(const char* line) {
    ctx.inputs = sim.in; ctx.nowMs = sim.t;
    ctx.settingsChanged = ctx.wantConfig = ctx.wantTelemetry = false;
    ctx.remoteChanged = ctx.wantRemote = false;
    size_t n = handleCommand(line, ctx, out, sizeof out);
    CHECK(n > 0 && out[n - 1] == '\n');
    JsonDocument d; deserializeJson(d, out);
    return d;
  }
};

TEST(cmd_pump_on_example_from_spec) {
  Cmd c;
  JsonDocument r = c.run("{\"command\":\"pump_on\",\"mode\":\"manual\"}");
  CHECK(r["ok"].as<bool>());
  CHECK(!strcmp(r["type"] | "", "ack"));
  CHECK(r["id"].isNull());
  CHECK(c.sim.c.pumpOn() && c.sim.c.runIsManual());
  CHECK(c.ctx.wantTelemetry);
}
TEST(cmd_echoes_id_and_duration) {
  Cmd c;
  JsonDocument r = c.run("{\"id\":77,\"command\":\"pump_on\",\"duration_s\":8}");
  CHECK(r["id"].as<int>() == 77);
  CHECK(r["ok"].as<bool>());
  CHECK(c.sim.c.remainingS(c.sim.t) == 8);
}
TEST(cmd_pump_on_rejected_with_reason_when_tank_empty) {
  Cmd c; c.sim.in.waterPct = 4;
  JsonDocument r = c.run("{\"id\":1,\"command\":\"pump_on\",\"mode\":\"manual\"}");
  CHECK(!r["ok"].as<bool>());
  CHECK(!strcmp(r["error"] | "", "reservoir_empty"));
  CHECK(!c.sim.c.pumpOn());
}
TEST(cmd_pump_on_rejected_when_water_sensor_invalid) {
  Cmd c; c.sim.in.waterValid = false;
  JsonDocument r = c.run("{\"command\":\"pump_on\"}");
  CHECK(!strcmp(r["error"] | "", "reservoir_sensor_fault"));
}
TEST(cmd_pump_on_invalid_mode_and_value) {
  Cmd c;
  CHECK(!strcmp(c.run("{\"command\":\"pump_on\",\"mode\":\"auto\"}")["error"] | "", "invalid_mode"));
  CHECK(!strcmp(c.run("{\"command\":\"pump_on\",\"duration_s\":\"x\"}")["error"] | "", "invalid_value"));
  CHECK(!strcmp(c.run("{\"command\":\"pump_on\",\"duration_s\":0}")["error"] | "", "invalid_value"));
  CHECK(!c.sim.c.pumpOn());
}
TEST(cmd_pump_off) {
  Cmd c;
  c.run("{\"command\":\"pump_on\"}");
  CHECK(c.sim.c.pumpOn());
  CHECK(c.run("{\"command\":\"pump_off\"}")["ok"].as<bool>());
  CHECK(!c.sim.c.pumpOn());
}
TEST(cmd_set_mode_changes_and_requests_persist) {
  Cmd c;
  CHECK(c.run("{\"command\":\"set_mode\",\"mode\":\"manual\"}")["ok"].as<bool>());
  CHECK(!c.sim.s.automaticMode);
  CHECK(c.ctx.settingsChanged);
  c.run("{\"command\":\"set_mode\",\"mode\":\"manual\"}");
  CHECK(!c.ctx.settingsChanged);
  CHECK(c.run("{\"command\":\"set_mode\",\"mode\":\"auto\"}")["ok"].as<bool>());
  CHECK(c.sim.s.automaticMode);
  CHECK(!strcmp(c.run("{\"command\":\"set_mode\",\"mode\":\"turbo\"}")["error"] | "", "invalid_mode"));
}
TEST(cmd_switching_to_manual_mode_stops_automatic_run_only) {
  Cmd c; c.sim.in.soilPct = 10; c.sim.pastBoot();
  CHECK(c.sim.c.pumpOn() && !c.sim.c.runIsManual());
  c.run("{\"command\":\"set_mode\",\"mode\":\"manual\"}");
  CHECK(!c.sim.c.pumpOn());

  Cmd d;
  d.run("{\"command\":\"pump_on\"}");
  d.run("{\"command\":\"set_mode\",\"mode\":\"manual\"}");
  CHECK(d.sim.c.pumpOn());
}
TEST(cmd_set_config_partial_and_validation) {
  Cmd c;
  CHECK(c.run("{\"command\":\"set_config\",\"soil_dry_pct\":40,\"soil_target_pct\":70}")["ok"].as<bool>());
  CHECK(c.sim.s.soilDryPct == 40 && c.sim.s.soilTargetPct == 70);
  CHECK(c.ctx.settingsChanged && c.ctx.wantConfig);
  CHECK(c.sim.s.waterLowPct == DEFAULT_WATER_LOW_PCT);

  Settings before = c.sim.s;
  JsonDocument r = c.run("{\"command\":\"set_config\",\"soil_dry_pct\":80}");
  CHECK(!r["ok"].as<bool>() && !strcmp(r["error"] | "", "invalid_soil_thresholds"));
  CHECK(c.sim.s.soilDryPct == before.soilDryPct);
  CHECK(!c.ctx.settingsChanged);

  r = c.run("{\"command\":\"set_config\",\"water_block_pct\":150}");
  CHECK(!strcmp(r["error"] | "", "invalid_value"));
  r = c.run("{\"command\":\"set_config\",\"max_run_s\":\"abc\"}");
  CHECK(!strcmp(r["error"] | "", "invalid_value"));
  r = c.run("{\"command\":\"set_config\",\"max_run_s\":10,\"manual_run_s\":20}");
  CHECK(!strcmp(r["error"] | "", "invalid_manual_run"));
}
TEST(cmd_calibrate_captures_current_reading) {
  Cmd c;
  c.ctx.soilRaw = 3050;
  CHECK(c.run("{\"command\":\"calibrate\",\"target\":\"soil_dry\"}")["ok"].as<bool>());
  CHECK_NEAR(c.sim.s.soilRawDry, 3050, 0.01);
  c.ctx.soilRaw = 1250;
  CHECK(c.run("{\"command\":\"calibrate\",\"target\":\"soil_wet\"}")["ok"].as<bool>());
  CHECK_NEAR(c.sim.s.soilRawWet, 1250, 0.01);
  c.ctx.distCm = 21.5f;
  CHECK(c.run("{\"command\":\"calibrate\",\"target\":\"tank_empty\"}")["ok"].as<bool>());
  CHECK_NEAR(c.sim.s.tankEmptyCm, 21.5f, 0.01);
  c.ctx.distCm = 3.5f;
  CHECK(c.run("{\"command\":\"calibrate\",\"target\":\"tank_full\"}")["ok"].as<bool>());
  CHECK_NEAR(c.sim.s.tankFullCm, 3.5f, 0.01);
  CHECK(c.ctx.settingsChanged);
}
TEST(cmd_calibrate_rejects_bad_input) {
  Cmd c;
  c.ctx.soilRawOk = false;
  CHECK(!strcmp(c.run("{\"command\":\"calibrate\",\"target\":\"soil_dry\"}")["error"] | "", "sensor_unavailable"));
  c.ctx.soilRawOk = true; c.ctx.soilRaw = c.sim.s.soilRawWet + 50;
  JsonDocument r = c.run("{\"command\":\"calibrate\",\"target\":\"soil_dry\"}");
  CHECK(!strcmp(r["error"] | "", "soil_calibration_too_close"));
  CHECK_NEAR(c.sim.s.soilRawDry, DEFAULT_SOIL_RAW_DRY, 0.01);
  CHECK(!strcmp(c.run("{\"command\":\"calibrate\",\"target\":\"foo\"}")["error"] | "", "invalid_target"));
  CHECK(!strcmp(c.run("{\"command\":\"calibrate\"}")["error"] | "", "invalid_target"));
}
TEST(cmd_calibrate_explicit_value) {
  Cmd c;
  CHECK(c.run("{\"command\":\"calibrate\",\"target\":\"soil_dry\",\"value\":3300}")["ok"].as<bool>());
  CHECK_NEAR(c.sim.s.soilRawDry, 3300, 0.01);
}
TEST(cmd_reset_faults) {
  Cmd c;
  c.sim.c.reportPumpDriverFault(c.sim.t);
  CHECK(c.sim.c.fault() != FaultCode::None);
  CHECK(c.run("{\"command\":\"reset_faults\"}")["ok"].as<bool>());
  CHECK(c.sim.c.fault() == FaultCode::None);
}
TEST(cmd_get_config_and_status_flags) {
  Cmd c;
  c.run("{\"command\":\"get_config\"}");  CHECK(c.ctx.wantConfig);
  c.run("{\"command\":\"get_status\"}");  CHECK(c.ctx.wantTelemetry);
}
TEST(cmd_malformed_input_is_rejected_safely) {
  Cmd c;
  CHECK(!strcmp(c.run("not json")["error"] | "", "invalid_json"));
  CHECK(!strcmp(c.run("[1,2,3]")["error"] | "", "invalid_json"));
  CHECK(!strcmp(c.run("{\"id\":3}")["error"] | "", "missing_command"));
  CHECK(!strcmp(c.run("{\"id\":3,\"command\":\"explode\"}")["error"] | "", "unknown_command"));
  CHECK(!strcmp(c.run("")["error"] | "", "invalid_json"));
  CHECK(!c.sim.c.pumpOn());
}

TEST(remote_config_defaults_are_safe) {
  RemoteConfig c = RemoteConfig::defaults();
  CHECK(!c.enabled);
  CHECK(c.mqttTls && c.mqttPort == 8883);
  const char* err = nullptr;
  CHECK(c.validate(&err));
}
TEST(remote_config_validation_rules) {
  const char* err = nullptr;
  RemoteConfig c = RemoteConfig::defaults();
  strcpy(c.deviceId, "0123456789abcdef");
  c.enabled = true;
  CHECK(!c.validate(&err) && !strcmp(err, "wifi_ssid_required"));
  strcpy(c.ssid, "MinhaRede");
  strcpy(c.wifiPass, "curta");
  CHECK(!c.validate(&err) && !strcmp(err, "wifi_password_too_short"));
  strcpy(c.wifiPass, "senhaboa123");
  CHECK(!c.validate(&err) && !strcmp(err, "invalid_mqtt_host"));
  strcpy(c.mqttHost, "bad host!");
  CHECK(!c.validate(&err) && !strcmp(err, "invalid_mqtt_host"));
  strcpy(c.mqttHost, "abc123.s1.eu.hivemq.cloud");
  CHECK(c.validate(&err));
  c.mqttPort = 0;
  CHECK(!c.validate(&err) && !strcmp(err, "invalid_mqtt_port"));
  c.mqttPort = 8883;
  strcpy(c.deviceId, "XYZ");
  CHECK(!c.validate(&err) && !strcmp(err, "invalid_device_id"));
  strcpy(c.deviceId, "0123456789abcdef");
  c.wifiPass[0] = '\0';
  CHECK(c.validate(&err));
  memset(c.ssid, 'A', sizeof c.ssid);
  CHECK(!c.validate(&err) && !strcmp(err, "invalid_value"));
}
TEST(cmd_set_remote_applies_and_requests_persist) {
  Cmd c;
  JsonDocument r = c.run("{\"id\":7,\"command\":\"set_remote\",\"enabled\":true,\"wifi_ssid\":\"Casa\","
                         "\"wifi_password\":\"12345678\",\"mqtt_host\":\"broker.exemplo.com\","
                         "\"mqtt_port\":8883,\"mqtt_tls\":true,\"mqtt_user\":\"u\",\"mqtt_password\":\"p\"}");
  CHECK(r["ok"].as<bool>() && r["id"].as<int>() == 7);
  CHECK(c.rc.enabled && !strcmp(c.rc.ssid, "Casa") && !strcmp(c.rc.wifiPass, "12345678"));
  CHECK(!strcmp(c.rc.mqttHost, "broker.exemplo.com") && c.rc.mqttPort == 8883 && c.rc.mqttTls);
  CHECK(!strcmp(c.rc.mqttUser, "u") && !strcmp(c.rc.mqttPass, "p"));
  CHECK(!strcmp(c.rc.deviceId, "0123456789abcdef"));
  CHECK(c.ctx.remoteChanged && c.ctx.wantRemote);
}
TEST(cmd_set_remote_partial_keeps_other_fields) {
  Cmd c;
  c.run("{\"command\":\"set_remote\",\"enabled\":true,\"wifi_ssid\":\"Casa\",\"wifi_password\":\"12345678\","
        "\"mqtt_host\":\"b.exemplo.com\"}");
  CHECK(c.run("{\"command\":\"set_remote\",\"mqtt_port\":1883,\"mqtt_tls\":false}")["ok"].as<bool>());
  CHECK(c.rc.mqttPort == 1883 && !c.rc.mqttTls);
  CHECK(!strcmp(c.rc.ssid, "Casa") && !strcmp(c.rc.wifiPass, "12345678"));
  c.run("{\"command\":\"set_remote\",\"enabled\":false}");
  CHECK(!c.rc.enabled);
}
TEST(cmd_set_remote_rejects_invalid_and_applies_nothing) {
  Cmd c;
  const RemoteConfig before = c.rc;
  CHECK(!strcmp(c.run("{\"command\":\"set_remote\",\"enabled\":true,\"wifi_ssid\":\"Casa\","
                      "\"wifi_password\":\"123\",\"mqtt_host\":\"b.com\"}")["error"] | "", "wifi_password_too_short"));
  CHECK(!c.ctx.remoteChanged && !c.rc.enabled && !memcmp(&before, &c.rc, sizeof before));
  CHECK(!strcmp(c.run("{\"command\":\"set_remote\",\"mqtt_port\":70000}")["error"] | "", "invalid_value"));
  CHECK(!strcmp(c.run("{\"command\":\"set_remote\",\"wifi_ssid\":123}")["error"] | "", "invalid_value"));
  CHECK(!strcmp(c.run("{\"command\":\"set_remote\",\"enabled\":\"yes\"}")["error"] | "", "invalid_value"));
  std::string big(80, 'x');
  std::string cmd = "{\"command\":\"set_remote\",\"wifi_ssid\":\"" + big + "\"}";
  CHECK(!strcmp(c.run(cmd.c_str())["error"] | "", "invalid_value"));
  CHECK(!strcmp(c.run("{\"command\":\"set_remote\",\"device_id\":\"ffffffffffffffff\"}")["error"] | "", "invalid_value"));
  CHECK(!strcmp(c.rc.deviceId, "0123456789abcdef"));
  CHECK(!c.ctx.remoteChanged);
}
TEST(remote_info_message_never_contains_passwords) {
  RemoteConfig rc = RemoteConfig::defaults();
  rc.enabled = true;
  strcpy(rc.ssid, "Casa"); strcpy(rc.wifiPass, "SEGREDO-WIFI-123");
  strcpy(rc.mqttHost, "b.exemplo.com"); strcpy(rc.mqttUser, "usr"); strcpy(rc.mqttPass, "SEGREDO-MQTT-456");
  strcpy(rc.deviceId, "0123456789abcdef");
  RemoteStatus st; st.wifiConnected = true; st.rssi = -61; strcpy(st.ip, "192.168.0.42"); st.mqttConnected = true;
  char buf[640];
  const size_t n = buildRemoteInfo(buf, sizeof buf, rc, st);
  CHECK(n > 0 && buf[n - 1] == '\n');
  CHECK(strstr(buf, "SEGREDO") == nullptr);
  JsonDocument d; deserializeJson(d, buf);
  CHECK(!strcmp(d["type"] | "", "remote"));
  CHECK(d["has_wifi_password"].as<bool>() && d["has_mqtt_password"].as<bool>());
  CHECK(!strcmp(d["device_id"] | "", "0123456789abcdef"));
  CHECK(d["wifi_connected"].as<bool>() && d["wifi_rssi"].as<int>() == -61);
  CHECK(!strcmp(d["ip"] | "", "192.168.0.42") && d["mqtt_connected"].as<bool>());
  CHECK(d["wifi_password"].isNull() && d["mqtt_password"].isNull());
  st.wifiConnected = false; st.mqttConnected = false;
  buildRemoteInfo(buf, sizeof buf, rc, st);
  deserializeJson(d, buf);
  CHECK(d["wifi_rssi"].isNull() && !strcmp(d["ip"] | "x", ""));
}
TEST(cmd_get_remote_flags) {
  Cmd c;
  CHECK(c.run("{\"command\":\"get_remote\"}")["ok"].as<bool>());
  CHECK(c.ctx.wantRemote && !c.ctx.remoteChanged);
}
TEST(mqtt_origin_is_restricted_to_pump_and_mode) {
  Cmd c;
  c.ctx.local = false;
  const char* blocked[] = {
    "{\"command\":\"set_config\",\"soil_dry_pct\":40}",
    "{\"command\":\"calibrate\",\"target\":\"soil_dry\",\"value\":3300}",
    "{\"command\":\"set_remote\",\"enabled\":true,\"wifi_ssid\":\"X\"}",
    "{\"command\":\"get_remote\"}",
    "{\"command\":\"reset_faults\"}"};
  const Settings s0 = c.sim.s;
  const RemoteConfig r0 = c.rc;
  for (const char* line : blocked) {
    JsonDocument r = c.run(line);
    CHECK(!r["ok"].as<bool>() && !strcmp(r["error"] | "", "local_only"));
    CHECK(!c.ctx.settingsChanged && !c.ctx.remoteChanged && !c.ctx.wantRemote);
  }
  CHECK(!memcmp(&s0, &c.sim.s, sizeof s0) && !memcmp(&r0, &c.rc, sizeof r0));

  c.sim.c.reportPumpDriverFault(c.sim.t);
  c.run("{\"command\":\"reset_faults\"}");
  CHECK(c.sim.c.fault() == FaultCode::PumpDriver);

  CHECK(c.run("{\"command\":\"set_mode\",\"mode\":\"manual\"}")["ok"].as<bool>());
  CHECK(c.run("{\"command\":\"get_status\"}")["ok"].as<bool>());
  CHECK(c.run("{\"command\":\"get_config\"}")["ok"].as<bool>());
  CHECK(c.run("{\"command\":\"pump_off\"}")["ok"].as<bool>());
}
TEST(mqtt_origin_pump_on_respects_all_safety_locks) {
  Cmd c;
  c.ctx.local = false;
  c.sim.in.waterPct = 5;
  c.sim.c.update(c.sim.t, c.sim.in);
  JsonDocument r = c.run("{\"command\":\"pump_on\",\"mode\":\"manual\"}");
  CHECK(!r["ok"].as<bool>() && !strcmp(r["error"] | "", "reservoir_empty"));
  CHECK(!c.sim.c.pumpOn());
  c.sim.in.waterValid = false;
  r = c.run("{\"command\":\"pump_on\"}");
  CHECK(!strcmp(r["error"] | "", "reservoir_sensor_fault") && !c.sim.c.pumpOn());
}
TEST(fail_closed_default_is_remote_origin) {
  CommandContext ctx;
  CHECK(!ctx.local);
}
TEST(mqtt_started_manual_run_survives_ble_disconnect) {
  Cmd c;
  c.sim.pastBoot();
  c.ctx.local = false;
  CHECK(c.run("{\"command\":\"pump_on\"}")["ok"].as<bool>());
  CHECK(c.sim.c.pumpOn());
  c.sim.c.onClientDisconnected(c.sim.t);
  CHECK(c.sim.c.pumpOn());
  c.sim.step(16000);
  CHECK(!c.sim.c.pumpOn());
  StopReason why = StopReason::None;
  CHECK(c.sim.lastStop(&why) && why == StopReason::Timeout);

  c.sim.step(6000);
  c.ctx.local = true;
  CHECK(c.run("{\"command\":\"pump_on\"}")["ok"].as<bool>());
  c.sim.c.onClientDisconnected(c.sim.t);
  CHECK(!c.sim.c.pumpOn());
}
TEST(automatic_irrigation_needs_no_connectivity) {
  // Nenhum canal (BLE/MQTT) é usado aqui: o controlador decide sozinho.
  Sim s;
  s.pastBoot();
  s.in.soilPct = 20;
  s.step(500);
  CHECK(s.c.pumpOn() && !s.c.runIsManual());
  s.in.soilPct = 65;
  s.step(500);
  CHECK(!s.c.pumpOn());
}

struct RSim {
  Settings s = Settings::defaults();
  RefillController r;
  SensorInputs in;
  uint32_t t = 0;

  RSim() {
    in.soilValid = true;  in.soilPct = 50;
    in.waterValid = true; in.waterPct = 50;
    in.rainHasWater = true;
    r.begin(&s, 0);
  }
  // Avança em passos de 100 ms; com a bomba 2 ligada o nível sobe `risePerS` %/s.
  void run(uint32_t ms, float risePerS = 0.0f) {
    for (uint32_t i = 0; i < ms; i += CONTROL_PERIOD_MS) {
      t += CONTROL_PERIOD_MS;
      if (r.on()) { in.waterPct += risePerS * 0.1f; if (in.waterPct > 100.0f) in.waterPct = 100.0f; }
      r.update(t, in);
    }
  }
  void pastBoot() { run(BOOT_GRACE_MS + 200); }
  bool lastStop(RefillStop* why) {
    RefillEvent e; bool found = false;
    while (r.popEvent(&e)) if (!e.started) { *why = e.reason; found = true; }
    return found;
  }
  int starts() {
    RefillEvent e; int n = 0;
    while (r.popEvent(&e)) if (e.started) n++;
    return n;
  }
};

TEST(refill_settings_defaults_and_validation) {
  Settings s = Settings::defaults();
  const char* err = nullptr;
  CHECK(s.validate(&err));
  CHECK(s.refillStartPct == DEFAULT_REFILL_START_PCT && s.refillStopPct == DEFAULT_REFILL_STOP_PCT);
  CHECK(s.refillAuto);

  Settings b = s; b.refillStartPct = 60; b.refillStopPct = 50;
  CHECK(!b.validate(&err) && !strcmp(err, "invalid_refill_thresholds"));
  b = s; b.refillStartPct = 50; b.refillStopPct = 55;
  CHECK(!b.validate(&err) && !strcmp(err, "invalid_refill_thresholds"));
  b = s; b.refillStopPct = 101;
  CHECK(!b.validate(&err) && !strcmp(err, "invalid_refill_thresholds"));
  b = s; b.refillMaxRunS = 4;
  CHECK(!b.validate(&err) && !strcmp(err, "invalid_refill_run"));
  b = s; b.refillMaxRunS = (uint16_t)(REFILL_HARD_LIMIT_MS / 1000UL);
  CHECK(!b.validate(&err) && !strcmp(err, "invalid_refill_run"));
  b = s; b.refillMaxRunS = (uint16_t)(REFILL_HARD_LIMIT_MS / 1000UL - 10);
  CHECK(b.validate(&err));

  b = s; b.trackerMinDeg = 100; b.trackerMaxDeg = 105;
  CHECK(!b.validate(&err) && !strcmp(err, "invalid_tracker_range"));
  b = s; b.trackerMinDeg = 50; b.trackerMaxDeg = 40;
  CHECK(!b.validate(&err) && !strcmp(err, "invalid_tracker_range"));
  b = s; b.trackerMaxDeg = 181;
  CHECK(!b.validate(&err) && !strcmp(err, "invalid_tracker_range"));
  b = s; b.trackerMinDeg = 0; b.trackerMaxDeg = 180;
  CHECK(b.validate(&err));
  b = s; b.trackerDeadbandPct = 0;
  CHECK(!b.validate(&err) && !strcmp(err, "invalid_tracker_deadband"));
  b = s; b.trackerDeadbandPct = 51;
  CHECK(!b.validate(&err) && !strcmp(err, "invalid_tracker_deadband"));
}

TEST(refill_auto_starts_when_low_and_stops_when_full) {
  RSim m; m.pastBoot();
  m.in.waterPct = 15;
  m.run(1000);
  CHECK(m.r.on() && !m.r.runIsManual());
  m.run(60000, 2.0f);
  CHECK(!m.r.on());
  RefillStop why = RefillStop::None;
  CHECK(m.lastStop(&why) && why == RefillStop::Full);
  CHECK(m.in.waterPct >= m.s.refillStopPct && m.in.waterPct < m.s.refillStopPct + 1.0f);
}

TEST(refill_hysteresis_no_start_between_limits_and_no_restart_after_full) {
  RSim m; m.pastBoot();
  m.in.waterPct = 50;
  m.run(60000);
  CHECK(!m.r.on());
  m.in.waterPct = 19;
  m.run(500);
  CHECK(m.r.on());
  m.run(60000, 2.0f);
  CHECK(!m.r.on());
  m.in.waterPct = 60;
  m.run(120000);
  CHECK(!m.r.on());
  CHECK(m.starts() == 1);
}

TEST(refill_resumes_after_rain_returns_while_still_below_stop) {
  RSim m; m.pastBoot();
  m.in.waterPct = 15; m.run(500);
  CHECK(m.r.on());
  m.in.waterPct = 40;
  m.in.rainHasWater = false;
  m.run(200);
  CHECK(!m.r.on());
  RefillStop why = RefillStop::None;
  CHECK(m.lastStop(&why) && why == RefillStop::RainEmpty);
  m.run(30000);
  CHECK(!m.r.on());
  m.in.rainHasWater = true;
  m.run(500);
  CHECK(m.r.on());
}

TEST(refill_never_runs_without_rain_water) {
  RSim m; m.pastBoot();
  m.in.rainHasWater = false;
  m.in.waterPct = 5;
  m.run(60000);
  CHECK(!m.r.on());
  CHECK(m.r.requestManualStart(m.t, m.in, 0) == RefillStartError::RainEmpty);
  CHECK(!m.r.on());
  CHECK(!strcmp(m.r.blockReason(m.in), "rain_empty"));
}

TEST(refill_stops_at_once_when_rain_tank_runs_dry) {
  RSim m; m.pastBoot();
  m.in.waterPct = 15; m.run(500);
  CHECK(m.r.on());
  m.in.rainHasWater = false;
  m.run(CONTROL_PERIOD_MS);
  CHECK(!m.r.on());
  RefillStop why = RefillStop::None;
  CHECK(m.lastStop(&why) && why == RefillStop::RainEmpty);
}

TEST(refill_needs_valid_reservoir_sensor) {
  RSim m; m.pastBoot();
  m.in.waterValid = false;
  m.in.waterPct = 0;
  m.run(60000);
  CHECK(!m.r.on());
  CHECK(m.r.requestManualStart(m.t, m.in, 0) == RefillStartError::ReservoirSensorFault);
  CHECK(!strcmp(m.r.blockReason(m.in), "reservoir_sensor"));

  m.in.waterValid = true; m.in.waterPct = 15; m.run(500);
  CHECK(m.r.on());
  m.in.waterValid = false;
  m.run(CONTROL_PERIOD_MS);
  CHECK(!m.r.on());
  RefillStop why = RefillStop::None;
  CHECK(m.lastStop(&why) && why == RefillStop::SensorFault);
}

TEST(refill_timeout_without_effect_latches_fault_after_two_cycles) {
  RSim m; m.s.refillMaxRunS = 20; m.pastBoot();
  m.in.waterPct = 15;
  m.run(1000);
  CHECK(m.r.on());
  m.run(21000);
  CHECK(!m.r.on());
  RefillStop why = RefillStop::None;
  CHECK(m.lastStop(&why) && why == RefillStop::Timeout);
  CHECK(m.r.fault() == RefillFault::None);

  m.run(MIN_OFF_BETWEEN_REFILLS_MS + 1000);
  CHECK(m.r.on());
  m.run(21000);
  CHECK(!m.r.on() && m.r.fault() == RefillFault::Ineffective);
  CHECK(!strcmp(refillFaultName(m.r.fault()), "refill_ineffective"));
  CHECK(!strcmp(m.r.blockReason(m.in), "refill_fault"));

  m.run(120000);
  CHECK(!m.r.on());
  CHECK(m.r.requestManualStart(m.t, m.in, 0) == RefillStartError::Fault);

  m.r.clearFaults();
  m.run(1000);
  CHECK(m.r.on());
}

TEST(refill_timeout_with_rising_level_is_not_a_fault) {
  RSim m; m.s.refillMaxRunS = 20; m.pastBoot();
  m.in.waterPct = 10;
  for (int cycle = 0; cycle < 4; cycle++) {
    m.run(1000, 0.5f);
    CHECK(m.r.on());
    m.run(21000, 0.5f);
    CHECK(!m.r.on());
    m.in.waterPct = 10;
    m.run(MIN_OFF_BETWEEN_REFILLS_MS + 500);
  }
  CHECK(m.r.fault() == RefillFault::None);
}

TEST(refill_manual_start_rules_and_limits) {
  RSim m; m.pastBoot();
  CHECK(m.r.requestManualStart(m.t, m.in, 0) == RefillStartError::None);
  CHECK(m.r.on() && m.r.runIsManual());
  CHECK(m.r.remainingS(m.t) == m.s.refillMaxRunS);
  CHECK(m.r.requestManualStart(m.t, m.in, 0) == RefillStartError::AlreadyOn);
  m.r.requestStop(m.t);
  CHECK(!m.r.on());
  CHECK(m.r.requestManualStart(m.t, m.in, 0) == RefillStartError::TooSoon);
  m.run(MIN_OFF_BETWEEN_REFILLS_MS + 100);
  CHECK(m.r.requestManualStart(m.t, m.in, 9999) == RefillStartError::None);
  CHECK(m.r.remainingS(m.t) == m.s.refillMaxRunS);
  m.run(3000);
  CHECK(m.r.remainingS(m.t) <= m.s.refillMaxRunS - 2);

  m.in.waterPct = 95;
  m.run(CONTROL_PERIOD_MS);
  CHECK(!m.r.on());
  m.run(MIN_OFF_BETWEEN_REFILLS_MS + 100);
  CHECK(m.r.requestManualStart(m.t, m.in, 0) == RefillStartError::AlreadyFull);
  CHECK(!strcmp(m.r.blockReason(m.in), "reservoir_full"));
}

TEST(refill_manual_run_works_in_manual_mode_and_auto_stays_off) {
  RSim m; m.s.refillAuto = false; m.pastBoot();
  m.in.waterPct = 5;
  m.run(120000);
  CHECK(!m.r.on());
  CHECK(m.r.requestManualStart(m.t, m.in, 10) == RefillStartError::None);
  m.run(11000);
  CHECK(!m.r.on());
  RefillStop why = RefillStop::None;
  CHECK(m.lastStop(&why) && why == RefillStop::Timeout);
}

TEST(refill_user_stop_holds_automatic_restart) {
  RSim m; m.pastBoot();
  m.in.waterPct = 15; m.run(500);
  CHECK(m.r.on() && !m.r.runIsManual());
  m.r.requestStop(m.t);
  m.run(200000);
  CHECK(!m.r.on());
  m.run(120000);
  CHECK(m.r.on());

  m.r.requestStop(m.t);
  m.r.clearAutoHold();
  m.run(MIN_OFF_BETWEEN_REFILLS_MS + 500);
  CHECK(m.r.on());
}

TEST(refill_waits_for_boot_grace) {
  RSim m;
  m.in.waterPct = 15;
  m.run(5000);
  CHECK(!m.r.on());
  m.run(6000);
  CHECK(m.r.on());
}

TEST(refill_driver_fault_latches_until_reset) {
  RSim m; m.pastBoot();
  m.in.waterPct = 15; m.run(500);
  CHECK(m.r.on());
  m.r.reportDriverFault(m.t);
  CHECK(!m.r.on() && m.r.fault() == RefillFault::Driver);
  m.run(120000);
  CHECK(!m.r.on());
  m.r.clearFaults();
  m.run(1000);
  CHECK(m.r.on());
}

TEST(refill_events_queue_is_bounded_and_ordered) {
  RSim m; m.s.refillMaxRunS = 5; m.pastBoot();
  m.in.waterPct = 10;
  m.run(1000);
  RefillEvent e;
  CHECK(m.r.popEvent(&e) && e.started && !e.manual);
  m.run(6000);
  CHECK(m.r.popEvent(&e) && !e.started && e.reason == RefillStop::Timeout);
  CHECK(!m.r.popEvent(&e));
}

TEST(float_debounce_confirms_only_after_stable_time) {
  DebouncedFlag f; f.begin(false, 0);
  uint32_t t = 0;
  for (; t < RAIN_FLOAT_WET_CONFIRM_MS - 100; t += 50) CHECK(!f.update(t, true, RAIN_FLOAT_WET_CONFIRM_MS, RAIN_FLOAT_DRY_CONFIRM_MS));
  for (; t < RAIN_FLOAT_WET_CONFIRM_MS + 200; t += 50) f.update(t, true, RAIN_FLOAT_WET_CONFIRM_MS, RAIN_FLOAT_DRY_CONFIRM_MS);
  CHECK(f.value());
  // "sem água" é mais rápido (protege a bomba): 1 s
  const uint32_t t0 = t;
  for (; t < t0 + RAIN_FLOAT_DRY_CONFIRM_MS - 100; t += 50) CHECK(f.update(t, false, RAIN_FLOAT_WET_CONFIRM_MS, RAIN_FLOAT_DRY_CONFIRM_MS));
  for (; t < t0 + RAIN_FLOAT_DRY_CONFIRM_MS + 200; t += 50) f.update(t, false, RAIN_FLOAT_WET_CONFIRM_MS, RAIN_FLOAT_DRY_CONFIRM_MS);
  CHECK(!f.value());
}

TEST(float_debounce_ignores_waves) {
  DebouncedFlag f; f.begin(false, 0);
  uint32_t t = 0;
  for (int i = 0; i < 400; i++, t += 50)
    f.update(t, (i / 5) % 2 == 0, RAIN_FLOAT_WET_CONFIRM_MS, RAIN_FLOAT_DRY_CONFIRM_MS);
  CHECK(!f.value());
  for (int i = 0; i < 100; i++, t += 50) f.update(t, true, RAIN_FLOAT_WET_CONFIRM_MS, RAIN_FLOAT_DRY_CONFIRM_MS);
  CHECK(f.value());
  for (int i = 0; i < 10; i++, t += 50)
    f.update(t, i < 5 ? false : true, RAIN_FLOAT_WET_CONFIRM_MS, RAIN_FLOAT_DRY_CONFIRM_MS);
  CHECK(f.value());
}

TEST(cmd_refill_on_off_and_errors) {
  Cmd c;
  c.sim.pastBoot();
  c.sim.in.waterPct = 30; c.sim.in.rainHasWater = true;
  JsonDocument r = c.run("{\"command\":\"refill_on\"}");
  CHECK(r["ok"].as<bool>() && c.rf.on() && c.rf.runIsManual() && c.ctx.wantTelemetry);
  CHECK(c.run("{\"command\":\"refill_on\"}")["ok"].as<bool>());
  CHECK(c.run("{\"command\":\"refill_off\"}")["ok"].as<bool>() && !c.rf.on());

  c.sim.t += 20000;
  c.sim.in.rainHasWater = false;
  r = c.run("{\"command\":\"refill_on\"}");
  CHECK(!r["ok"].as<bool>() && !strcmp(r["error"] | "", "rain_empty") && !c.rf.on());
  c.sim.in.rainHasWater = true; c.sim.in.waterPct = 95;
  r = c.run("{\"command\":\"refill_on\"}");
  CHECK(!strcmp(r["error"] | "", "already_full"));
  c.sim.in.waterPct = 30; c.sim.in.waterValid = false;
  r = c.run("{\"command\":\"refill_on\"}");
  CHECK(!strcmp(r["error"] | "", "reservoir_sensor_fault"));
  c.sim.in.waterValid = true;
  r = c.run("{\"command\":\"refill_on\",\"duration_s\":\"x\"}");
  CHECK(!strcmp(r["error"] | "", "invalid_value"));
  r = c.run("{\"command\":\"refill_on\",\"duration_s\":0}");
  CHECK(!strcmp(r["error"] | "", "invalid_value"));
  r = c.run("{\"command\":\"refill_on\",\"duration_s\":45}");
  CHECK(r["ok"].as<bool>() && c.rf.remainingS(c.sim.t) == 45);
}

TEST(cmd_set_refill_mode) {
  Cmd c;
  JsonDocument r = c.run("{\"command\":\"set_refill_mode\",\"mode\":\"manual\"}");
  CHECK(r["ok"].as<bool>() && !c.sim.s.refillAuto && c.ctx.settingsChanged && c.ctx.wantConfig);
  r = c.run("{\"command\":\"set_refill_mode\",\"mode\":\"manual\"}");
  CHECK(r["ok"].as<bool>() && !c.ctx.settingsChanged);
  r = c.run("{\"command\":\"set_refill_mode\",\"mode\":\"auto\"}");
  CHECK(r["ok"].as<bool>() && c.sim.s.refillAuto && c.ctx.settingsChanged);
  r = c.run("{\"command\":\"set_refill_mode\",\"mode\":\"turbo\"}");
  CHECK(!strcmp(r["error"] | "", "invalid_mode"));
  r = c.run("{\"command\":\"set_refill_mode\"}");
  CHECK(!strcmp(r["error"] | "", "invalid_mode"));

  // sair do automático interrompe um ciclo automático (mas não um manual)
  c.sim.pastBoot(); c.rf.begin(&c.sim.s, 0);
  c.sim.in.waterPct = 10; c.sim.in.rainHasWater = true;
  c.rf.update(c.sim.t, c.sim.in);
  CHECK(c.rf.on() && !c.rf.runIsManual());
  CHECK(c.run("{\"command\":\"set_refill_mode\",\"mode\":\"manual\"}")["ok"].as<bool>());
  CHECK(!c.rf.on());
}

TEST(cmd_set_tracker_rules) {
  Cmd c;
  c.sim.s.trackerAuto = true;
  JsonDocument r = c.run("{\"command\":\"set_tracker\",\"mode\":\"manual\",\"angle\":45}");
  CHECK(r["ok"].as<bool>() && !c.sim.s.trackerAuto && c.ctx.settingsChanged && c.ctx.wantTelemetry && c.ctx.wantConfig);
  r = c.run("{\"command\":\"set_tracker\",\"angle\":30}");
  CHECK(r["ok"].as<bool>() && !c.sim.s.trackerAuto && !c.ctx.settingsChanged);
  r = c.run("{\"command\":\"set_tracker\",\"mode\":\"auto\"}");
  CHECK(r["ok"].as<bool>() && c.sim.s.trackerAuto && c.ctx.settingsChanged);
  r = c.run("{\"command\":\"set_tracker\",\"mode\":\"auto\",\"angle\":30}");
  CHECK(!strcmp(r["error"] | "", "invalid_value") && c.sim.s.trackerAuto);
  r = c.run("{\"command\":\"set_tracker\"}");
  CHECK(!strcmp(r["error"] | "", "invalid_value"));
  r = c.run("{\"command\":\"set_tracker\",\"angle\":181}");
  CHECK(!strcmp(r["error"] | "", "invalid_value"));
  r = c.run("{\"command\":\"set_tracker\",\"angle\":\"90\"}");
  CHECK(!strcmp(r["error"] | "", "invalid_value"));
  r = c.run("{\"command\":\"set_tracker\",\"mode\":\"sol\"}");
  CHECK(!strcmp(r["error"] | "", "invalid_mode"));
}

TEST(cmd_set_config_refill_and_tracker_keys) {
  Cmd c;
  JsonDocument r = c.run("{\"command\":\"set_config\",\"refill_start_pct\":15,\"refill_stop_pct\":80,"
                         "\"refill_max_run_s\":120,\"tracker_min_deg\":10,\"tracker_max_deg\":170,"
                         "\"tracker_deadband_pct\":5,\"tracker_invert\":true}");
  CHECK(r["ok"].as<bool>() && c.ctx.settingsChanged && c.ctx.wantConfig);
  CHECK(c.sim.s.refillStartPct == 15 && c.sim.s.refillStopPct == 80 && c.sim.s.refillMaxRunS == 120);
  CHECK(c.sim.s.trackerMinDeg == 10 && c.sim.s.trackerMaxDeg == 170 && c.sim.s.trackerDeadbandPct == 5);
  CHECK(c.sim.s.trackerInvert);

  const Settings before = c.sim.s;
  r = c.run("{\"command\":\"set_config\",\"refill_start_pct\":50,\"refill_stop_pct\":55}");
  CHECK(!strcmp(r["error"] | "", "invalid_refill_thresholds") && c.sim.s.refillStartPct == before.refillStartPct);
  r = c.run("{\"command\":\"set_config\",\"refill_max_run_s\":2000}");
  CHECK(!strcmp(r["error"] | "", "invalid_refill_run"));
  r = c.run("{\"command\":\"set_config\",\"tracker_min_deg\":100,\"tracker_max_deg\":105}");
  CHECK(!strcmp(r["error"] | "", "invalid_tracker_range"));
  r = c.run("{\"command\":\"set_config\",\"tracker_deadband_pct\":0}");
  CHECK(!strcmp(r["error"] | "", "invalid_tracker_deadband"));
  r = c.run("{\"command\":\"set_config\",\"tracker_invert\":\"sim\"}");
  CHECK(!strcmp(r["error"] | "", "invalid_value"));
  r = c.run("{\"command\":\"set_config\",\"refill_max_run_s\":100000}");
  CHECK(!strcmp(r["error"] | "", "invalid_value"));
  CHECK(c.sim.s.trackerMinDeg == before.trackerMinDeg && c.sim.s.trackerInvert == before.trackerInvert);
}

TEST(mqtt_origin_may_drive_refill_and_tracker_but_not_change_limits) {
  Cmd c;
  c.ctx.local = false;
  c.sim.pastBoot();
  c.sim.in.waterPct = 30; c.sim.in.rainHasWater = true;
  CHECK(c.run("{\"command\":\"refill_on\"}")["ok"].as<bool>() && c.rf.on());
  CHECK(c.run("{\"command\":\"refill_off\"}")["ok"].as<bool>() && !c.rf.on());
  CHECK(c.run("{\"command\":\"set_refill_mode\",\"mode\":\"manual\"}")["ok"].as<bool>());
  CHECK(c.run("{\"command\":\"set_tracker\",\"mode\":\"manual\",\"angle\":60}")["ok"].as<bool>());
  JsonDocument r = c.run("{\"command\":\"set_config\",\"refill_stop_pct\":100}");
  CHECK(!strcmp(r["error"] | "", "local_only") && c.sim.s.refillStopPct == DEFAULT_REFILL_STOP_PCT);
  r = c.run("{\"command\":\"set_config\",\"tracker_invert\":true}");
  CHECK(!strcmp(r["error"] | "", "local_only") && !c.sim.s.trackerInvert);
}

TEST(cmd_refill_commands_without_refill_support_fail_safely) {
  Cmd c;
  c.ctx.refill = nullptr; c.ctx.tracker = nullptr;
  CHECK(!strcmp(c.run("{\"command\":\"refill_on\"}")["error"] | "", "unknown_command"));
  CHECK(!strcmp(c.run("{\"command\":\"refill_off\"}")["error"] | "", "unknown_command"));
  CHECK(!strcmp(c.run("{\"command\":\"set_refill_mode\",\"mode\":\"auto\"}")["error"] | "", "unknown_command"));
  CHECK(!strcmp(c.run("{\"command\":\"set_tracker\",\"angle\":10}")["error"] | "", "unknown_command"));
  CHECK(c.run("{\"command\":\"reset_faults\"}")["ok"].as<bool>());
}

TEST(cmd_reset_faults_also_clears_refill_fault) {
  Cmd c;
  c.rf.reportDriverFault(0);
  CHECK(c.rf.fault() == RefillFault::Driver);
  CHECK(c.run("{\"command\":\"reset_faults\"}")["ok"].as<bool>());
  CHECK(c.rf.fault() == RefillFault::None);
}

TEST(telemetry_carries_refill_and_tracker_fields) {
  TelemetryData t = sampleTelemetry();
  t.refillOn = true; t.refillManual = true; t.refillRemainingS = 120; t.refillAuto = false;
  t.rainWater = true; t.refillBlock = "none"; t.refillFault = "none";
  t.sunValid = true; t.sunAngle = 117; t.sunLightPct = 61.6f; t.sunLeftPct = 58.2f; t.sunRightPct = 65.0f;
  t.trackerAuto = true; t.sunState = "tracking";
  char buf[768];
  CHECK(buildTelemetry(buf, sizeof buf, t) > 0);
  JsonDocument d; CHECK(deserializeJson(d, buf) == DeserializationError::Ok);
  CHECK(d["refill_status"].as<bool>() && d["refill_manual"].as<bool>());
  CHECK(d["refill_remaining_s"].as<int>() == 120 && !d["refill_auto"].as<bool>());
  CHECK(d["rain_water"].as<bool>() && !strcmp(d["refill_block"] | "", "none") && !strcmp(d["refill_fault"] | "", "none"));
  CHECK(d["sun_angle"].as<int>() == 117 && d["sun_light"].as<int>() == 62);
  CHECK(d["sun_left"].as<int>() == 58 && d["sun_right"].as<int>() == 65);
  CHECK(d["tracker_auto"].as<bool>() && !strcmp(d["sun_state"] | "", "tracking"));
  // os campos antigos continuam com os mesmos nomes
  CHECK(d["soil_humidity"].as<int>() == 65 && d["water_level"].as<int>() == 75);
}

TEST(telemetry_sun_values_are_null_without_ldr_reading) {
  TelemetryData t = sampleTelemetry();
  t.sunValid = false;
  char buf[768];
  CHECK(buildTelemetry(buf, sizeof buf, t) > 0);
  JsonDocument d; deserializeJson(d, buf);
  CHECK(d["sun_light"].isNull() && d["sun_left"].isNull() && d["sun_right"].isNull());
  CHECK(!d["sun_angle"].isNull());
}

TEST(telemetry_worst_case_fits_the_mqtt_message_cap) {
  TelemetryData t;
  t.seq = 4294967295u; t.uptimeS = 4294967295u;
  t.soilValid = t.tempValid = t.airValid = t.waterValid = t.distValid = true;
  t.soilPct = 100; t.soilRaw = 4095; t.tempC = -40.5f; t.airHumPct = 100; t.waterPct = 100; t.waterDistCm = 200.0f;
  t.pumpOn = t.pumpManual = true; t.pumpRemainingS = 65535; t.cooldownRemainingS = 65535; t.automaticMode = true;
  t.pumpBlock = "reservoir_sensor"; t.fault = "irrigation_ineffective";
  t.refillOn = t.refillManual = true; t.refillRemainingS = 65535; t.refillAuto = true; t.rainWater = true;
  t.refillBlock = "reservoir_sensor"; t.refillFault = "refill_ineffective";
  t.sunValid = true; t.sunAngle = 180; t.sunLightPct = t.sunLeftPct = t.sunRightPct = 100;
  t.trackerAuto = true; t.sunState = "sensor_fault";
  char buf[1024];
  const size_t n = buildTelemetry(buf, sizeof buf, t);
  CHECK(n > 0);
  CHECK(n < 700);
  printf("  (pior caso) telemetria = %zu bytes\n", n);
}

TEST(config_message_carries_refill_and_tracker_settings) {
  Settings s = Settings::defaults();
  s.trackerInvert = true; s.refillAuto = false; s.trackerAuto = false;
  char buf[768];
  const size_t n = buildConfig(buf, sizeof buf, s);
  CHECK(n > 0 && n < 700);
  JsonDocument d; deserializeJson(d, buf);
  CHECK(d["refill_start_pct"].as<int>() == DEFAULT_REFILL_START_PCT);
  CHECK(d["refill_stop_pct"].as<int>() == DEFAULT_REFILL_STOP_PCT);
  CHECK(d["refill_max_run_s"].as<int>() == DEFAULT_REFILL_MAX_RUN_S);
  CHECK(!d["refill_auto"].as<bool>() && !d["tracker_auto"].as<bool>() && d["tracker_invert"].as<bool>());
  CHECK(d["tracker_min_deg"].as<int>() == DEFAULT_TRACKER_MIN_DEG && d["tracker_max_deg"].as<int>() == DEFAULT_TRACKER_MAX_DEG);
  CHECK(d["tracker_deadband_pct"].as<int>() == DEFAULT_TRACKER_DEADBAND_PCT);
  // os campos antigos continuam
  CHECK(d["soil_dry_pct"].as<int>() == DEFAULT_SOIL_DRY_PCT && d["automatic_mode"].as<bool>());
}

struct SunRig {
  Settings s = Settings::defaults();
  SunTracker tk;
  uint32_t t = 0;
  float sunDeg = 90.0f;
  float intensityPct = 60.0f;
  float noisePct = 0.0f;
  bool saturated = false, valid = true;
  uint32_t rng = 12345;

  SunRig() { tk.begin(&s, 0); }
  float rnd() { rng = rng * 1664525u + 1013904223u; return (float)((rng >> 8) & 0xFFFF) / 65535.0f * 2.0f - 1.0f; }
  static float resp(float deg) { const float c = cosf(deg * 3.14159265f / 180.0f); return c > 0.0f ? c : 0.0f; }
  static float clamp01(float v) { return v < 0.0f ? 0.0f : (v > 100.0f ? 100.0f : v); }
  TrackerInputs inputs() {
    TrackerInputs in;
    const float a = (float)tk.angle();
    in.valid = valid;
    in.leftPct  = clamp01(intensityPct * resp(sunDeg - (a - 25.0f)) + noisePct * rnd());
    in.rightPct = clamp01(intensityPct * resp(sunDeg - (a + 25.0f)) + noisePct * rnd());
    in.saturated = saturated;
    return in;
  }
  void run(uint32_t ms) {
    for (uint32_t i = 0; i < ms; i += 10) { t += 10; tk.update(t, inputs()); }
  }
  int spanOver(uint32_t ms) {
    int lo = tk.angle(), hi = lo;
    for (uint32_t i = 0; i < ms; i += 100) { run(100); lo = tk.angle() < lo ? tk.angle() : lo; hi = tk.angle() > hi ? tk.angle() : hi; }
    return hi - lo;
  }
};

TEST(tracker_starts_at_home_and_waits_for_light_data) {
  SunRig r;
  CHECK(r.tk.angle() == TRACKER_HOME_DEG);
  CHECK(!r.tk.haveLight());
  CHECK(r.tk.state() == TrackerState::SensorFault);
}

TEST(tracker_finds_the_sun_and_stays_there) {
  SunRig r;
  r.sunDeg = 120.0f;
  r.run(60000);
  CHECK(abs(r.tk.angle() - 120) <= 6);
  CHECK(r.tk.state() == TrackerState::Aligned);
  CHECK(r.spanOver(60000) <= 1);
}

TEST(tracker_finds_the_sun_on_the_other_side_too) {
  SunRig r;
  r.sunDeg = 55.0f;
  r.run(60000);
  CHECK(abs(r.tk.angle() - 55) <= 6);
  CHECK(r.tk.state() == TrackerState::Aligned);
}

TEST(tracker_follows_a_moving_sun) {
  SunRig r;
  r.sunDeg = 60.0f; r.run(30000);
  CHECK(abs(r.tk.angle() - 60) <= 6);
  int worst = 0;
  for (int i = 0; i < 100; i++) {
    r.sunDeg += 0.5f; r.run(1000);
    const int e = abs(r.tk.angle() - (int)r.sunDeg);
    if (e > worst) worst = e;
  }
  CHECK(worst <= 8);
  CHECK(abs(r.tk.angle() - 110) <= 8);
}

TEST(tracker_is_stable_with_noisy_ldr) {
  SunRig r;
  r.sunDeg = 100.0f; r.noisePct = 1.5f;
  r.run(60000);
  CHECK(abs(r.tk.angle() - 100) <= 8);
  CHECK(r.spanOver(120000) <= 3);
}

TEST(tracker_holds_in_the_dark) {
  SunRig r;
  r.run(10000);
  r.sunDeg = 140.0f; r.intensityPct = 3.0f;
  r.run(3000);
  const int a = r.tk.angle();
  CHECK(abs(a - TRACKER_HOME_DEG) <= 2);
  CHECK(r.spanOver(20UL * 60UL * 1000UL) == 0);
  CHECK(r.tk.state() == TrackerState::Dark);
}

TEST(tracker_returns_to_center_after_a_long_night) {
  SunRig r;
  r.sunDeg = 150.0f; r.run(60000);
  CHECK(r.tk.angle() > 135);
  r.intensityPct = 0.0f;
  r.run(TRACKER_DARK_RETURN_MS - 60000);
  CHECK(r.tk.angle() > 135);
  r.run(120000);
  CHECK(r.tk.angle() == TRACKER_HOME_DEG && r.tk.state() == TrackerState::Dark);
  r.intensityPct = 60.0f; r.sunDeg = 60.0f;
  r.run(60000);
  CHECK(abs(r.tk.angle() - 60) <= 6);
}

TEST(tracker_short_cloud_does_not_trigger_the_night_return) {
  SunRig r;
  r.sunDeg = 140.0f; r.run(60000);
  const int a = r.tk.angle();
  r.intensityPct = 1.0f; r.run(10UL * 60UL * 1000UL);
  r.intensityPct = 60.0f; r.run(30000);
  CHECK(abs(r.tk.angle() - a) <= 2);
}

TEST(tracker_holds_when_ldr_divider_saturates) {
  SunRig r;
  r.sunDeg = 130.0f; r.saturated = true;
  r.run(60000);
  CHECK(r.tk.angle() == TRACKER_HOME_DEG);
  CHECK(r.tk.state() == TrackerState::Saturated);
  r.saturated = false;
  r.run(60000);
  CHECK(abs(r.tk.angle() - 130) <= 6);
}

TEST(tracker_holds_without_ldr_readings) {
  SunRig r;
  r.sunDeg = 130.0f; r.valid = false;
  r.run(30000);
  CHECK(r.tk.angle() == TRACKER_HOME_DEG && r.tk.state() == TrackerState::SensorFault);
}

TEST(tracker_respects_mechanical_limits) {
  SunRig r;
  r.sunDeg = 175.0f;
  r.run(90000);
  CHECK(r.tk.angle() == r.s.trackerMaxDeg);
  CHECK(r.tk.state() == TrackerState::Limit);
  SunRig lo;
  lo.sunDeg = 5.0f;
  lo.run(90000);
  CHECK(lo.tk.angle() == lo.s.trackerMinDeg);
  CHECK(lo.tk.state() == TrackerState::Limit);

  SunRig n;
  n.sunDeg = 90.0f; n.run(5000);
  n.s.trackerMinDeg = 100; n.s.trackerMaxDeg = 120;
  n.run(5000);
  CHECK(n.tk.angle() >= 100 && n.tk.angle() <= 120);
}

TEST(tracker_invert_flips_the_direction) {
  SunRig a, b;
  b.s.trackerInvert = true;
  a.sunDeg = b.sunDeg = 130.0f;
  a.run(30000); b.run(30000);
  CHECK(a.tk.angle() > 120);
  CHECK(b.tk.angle() <= b.s.trackerMinDeg + 1);
}

TEST(tracker_manual_mode_goes_to_the_angle_and_ignores_the_light) {
  SunRig r;
  r.s.trackerAuto = false;
  r.sunDeg = 140.0f;
  r.tk.setManualAngle(45);
  r.run(20000);
  CHECK(r.tk.angle() == 45 && r.tk.state() == TrackerState::Manual);
  r.tk.setManualAngle(5);
  r.run(20000);
  CHECK(r.tk.angle() == r.s.trackerMinDeg);
  r.tk.setManualAngle(179);
  r.run(20000);
  CHECK(r.tk.angle() == r.s.trackerMaxDeg);
}

TEST(tracker_manual_move_is_gradual_not_a_jump) {
  SunRig r;
  r.s.trackerAuto = false;
  r.tk.setManualAngle(150);
  r.run(TRACKER_STEP_PERIOD_MS + 20);
  CHECK(r.tk.angle() > TRACKER_HOME_DEG && r.tk.angle() <= TRACKER_HOME_DEG + TRACKER_MANUAL_STEP_DEG);
}

TEST(tracker_manual_to_auto_resumes_from_current_angle) {
  SunRig r;
  r.sunDeg = 100.0f; r.run(30000);
  r.s.trackerAuto = false; r.tk.setManualAngle(r.tk.angle());
  r.run(2000);
  const int held = r.tk.angle();
  r.s.trackerAuto = true;
  r.sunDeg = 110.0f; r.run(30000);
  CHECK(abs(r.tk.angle() - 110) <= 6 && abs(held - 100) <= 6);
}

TEST(tracker_filter_does_not_depend_on_loop_rate) {
  SunRig fast, slow;
  fast.sunDeg = slow.sunDeg = 120.0f;
  fast.run(60000);
  for (uint32_t i = 0; i < 60000; i += 50) { slow.t += 50; slow.tk.update(slow.t, slow.inputs()); }
  CHECK(abs(fast.tk.angle() - slow.tk.angle()) <= 2);
}

TEST(tracker_state_names) {
  CHECK(!strcmp(trackerStateName(TrackerState::Manual), "manual"));
  CHECK(!strcmp(trackerStateName(TrackerState::Tracking), "tracking"));
  CHECK(!strcmp(trackerStateName(TrackerState::Aligned), "aligned"));
  CHECK(!strcmp(trackerStateName(TrackerState::Dark), "dark"));
  CHECK(!strcmp(trackerStateName(TrackerState::Saturated), "saturated"));
  CHECK(!strcmp(trackerStateName(TrackerState::SensorFault), "sensor_fault"));
  CHECK(!strcmp(trackerStateName(TrackerState::Limit), "limit"));
}

int main() {
  for (int i = 0; i < g_n; i++) {
    g_test = g_tests[i].n;
    int before = g_fail;
    g_tests[i].f();
    printf("%s %s\n", g_fail == before ? "[ok]   " : "[FAIL] ", g_test);
  }
  printf("\n%d verificações aprovadas, %d falharam (%d testes)\n", g_pass, g_fail, g_n);
  return g_fail ? 1 : 0;
}
