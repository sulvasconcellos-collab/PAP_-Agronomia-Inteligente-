#pragma once

#include <stdint.h>

#define PIN_SOLO_ADC      34   // AO do sensor de umidade do solo (ADC1_CH6, só entrada)
#define PIN_SOLO_POWER    32   // VCC do sensor de solo (chaveado: só liga durante a leitura)
#define PIN_DHT           13   // DATA do DHT22
#define PIN_RELE          26   // IN do módulo relé
#define PIN_US_TRIG       25   // TRIG do sensor ultrassônico
#define PIN_US_ECHO       27   // ECHO do sensor ultrassônico (OBRIGATÓRIO divisor 5V -> 3,3V)

// --- Reabastecimento com água da chuva (bomba 2: caixa da chuva -> reservatório) ---
#define PIN_RELE_REFILL   23   // IN do 2º módulo relé (bomba de reabastecimento)
#define PIN_RAIN_FLOAT    33   // boia da caixa da chuva (entrada com pull-up interno)

#define PIN_LDR_LEFT      36   // divisor do LDR esquerdo  (ADC1_CH0)
#define PIN_LDR_RIGHT     39   // divisor do LDR direito   (ADC1_CH3)
#define PIN_SERVO         18   // sinal (laranja/amarelo) do micro servo

#ifndef SOIL_SENSOR_RESISTIVE
#define SOIL_SENSOR_RESISTIVE  1
#endif

#define SOIL_SETTLE_MS            150UL

#ifndef RELAY_ACTIVE_LOW
#define RELAY_ACTIVE_LOW  1
#endif

#ifndef RELAY_OPEN_DRAIN_MODE
#define RELAY_OPEN_DRAIN_MODE  0
#endif

#define PUMP_HARD_LIMIT_MS     (180UL * 1000UL)

#define BLE_DEVICE_NAME        "Domotica-ESP32"
#define BLE_SERVICE_UUID       "a7e30001-6d0b-4a0e-8f3e-d0a07c1c0001"
#define BLE_TX_CHAR_UUID       "a7e30002-6d0b-4a0e-8f3e-d0a07c1c0001"
#define BLE_RX_CHAR_UUID       "a7e30003-6d0b-4a0e-8f3e-d0a07c1c0001"
#define BLE_PREFERRED_MTU      185
#define BLE_MAX_CHUNK          180

#ifndef BLE_REQUIRE_PAIRING
#define BLE_REQUIRE_PAIRING    0
#endif
#ifndef BLE_PASSKEY
#define BLE_PASSKEY            123456
#endif

#define MQTT_TOPIC_ROOT           "domotica"
#define REMOTE_TELEMETRY_PERIOD_MS  5000UL
#define WIFI_RETRY_MS              15000UL
#define MQTT_RETRY_MIN_MS           2000UL
#define MQTT_RETRY_MAX_MS          60000UL
#define MQTT_KEEPALIVE_S              30
#define MQTT_BUFFER_BYTES           1024
#define MQTT_SOCKET_TIMEOUT_S          5
#define REMOTE_TASK_STACK_BYTES    16384
#define NTP_WAIT_MS                20000UL
#ifndef MQTT_TLS_INSECURE
#define MQTT_TLS_INSECURE              0
#endif

#define SOIL_SAMPLE_PERIOD_MS      1000UL
#define DHT_SAMPLE_PERIOD_MS       3000UL
#define ULTRASONIC_PING_PERIOD_MS   200UL
#define CONTROL_PERIOD_MS           100UL
#define TELEMETRY_PERIOD_MS        2000UL
#define SERIAL_LOG_PERIOD_MS       5000UL
#define WATCHDOG_TIMEOUT_S           10

#define SOIL_RAW_MIN_VALID         150
#if SOIL_SENSOR_RESISTIVE
#define SOIL_RAW_MAX_VALID        4095
#else
#define SOIL_RAW_MAX_VALID        4050
#endif
#define SOIL_FILTER_WINDOW           5
#define SOIL_ADC_OVERSAMPLE         16

#define ULTRASONIC_WINDOW            5
#define ULTRASONIC_MIN_VALID_PINGS   3
#define ULTRASONIC_MIN_CM          2.0f
#define ULTRASONIC_MAX_CM        200.0f
#define ULTRASONIC_TIMEOUT_US    25000UL

// Dados do DHT22 mais velhos que isso são considerados inválidos (sensor falhou).
#define DHT_STALE_MS             30000UL

// Tempo após o boot em que a irrigação automática não parte (sensores estabilizam).
#define BOOT_GRACE_MS            10000UL

#if SOIL_SENSOR_RESISTIVE
// Resistivo (FC-28) a 3,3 V: ~3900–4095 ao ar/solo seco; ~1000–1600 na água.
#define DEFAULT_SOIL_RAW_DRY      3900
#define DEFAULT_SOIL_RAW_WET      1200
#else
// Capacitivo v1.2 a 3,3 V: ~3000–3300 no ar; ~1200–1600 na água.
#define DEFAULT_SOIL_RAW_DRY      3200
#define DEFAULT_SOIL_RAW_WET      1400
#endif

// Calibração do reservatório: distância (cm) do sensor até a água.
#define DEFAULT_TANK_EMPTY_CM     20.0f
#define DEFAULT_TANK_FULL_CM       4.0f

#define DEFAULT_SOIL_DRY_PCT        35
#define DEFAULT_SOIL_TARGET_PCT     60
#define DEFAULT_WATER_LOW_PCT       25
#define DEFAULT_WATER_BLOCK_PCT     10
#define DEFAULT_MAX_RUN_S           30
#define DEFAULT_MANUAL_RUN_S        15
#define DEFAULT_COOLDOWN_S         600
#define MIN_OFF_BETWEEN_RUNS_MS   5000UL

#define INEFFECTIVE_MIN_RISE_PCT     2.0f
#define INEFFECTIVE_MAX_CYCLES       3

#define REFILL_HARD_LIMIT_MS   (900UL * 1000UL)

#ifndef RAIN_FLOAT_ACTIVE_LOW
#define RAIN_FLOAT_ACTIVE_LOW  1
#endif
#define RAIN_FLOAT_SAMPLE_MS        50UL
#define RAIN_FLOAT_WET_CONFIRM_MS 3000UL
#define RAIN_FLOAT_DRY_CONFIRM_MS 1000UL

#define MIN_OFF_BETWEEN_REFILLS_MS 15000UL

#define REFILL_INEFFECTIVE_MIN_RISE_PCT  3.0f
#define REFILL_INEFFECTIVE_MAX_CYCLES    2

#define DEFAULT_REFILL_START_PCT   20
#define DEFAULT_REFILL_STOP_PCT    90
#define DEFAULT_REFILL_MAX_RUN_S  300
#define REFILL_MIN_HYSTERESIS_PCT  10

#define SERVO_PWM_HZ            50
#define SERVO_PULSE_MIN_US     500         // 0°   (SG90/MG90: 500–2400 µs; ajuste se o servo bater no fim)
#define SERVO_PULSE_MAX_US    2400         // 180°
#define SERVO_LEDC_CHANNEL       4

#define LDR_SAMPLE_PERIOD_MS    50UL
#define LDR_ADC_OVERSAMPLE      16
#define LDR_SATURATED_RAW     4000

#define TRACKER_STEP_PERIOD_MS 200UL
#define TRACKER_STEP_DEG         1
#define TRACKER_FAST_STEP_DEG    3
#define TRACKER_FAST_DIFF_PCT   25
#define TRACKER_MANUAL_STEP_DEG  3
#define TRACKER_SMOOTH_ALPHA     0.25f
#define TRACKER_DARK_PCT         4.0f
#define TRACKER_HOME_DEG        90
#define TRACKER_DARK_RETURN_MS (30UL * 60UL * 1000UL)

#define DEFAULT_TRACKER_AUTO         1
#define DEFAULT_TRACKER_MIN_DEG     20
#define DEFAULT_TRACKER_MAX_DEG    160
#define DEFAULT_TRACKER_DEADBAND_PCT 4
#define DEFAULT_TRACKER_INVERT       0
