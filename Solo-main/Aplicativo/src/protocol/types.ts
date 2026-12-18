// Tipos das mensagens trocadas com o ESP32. Espelham Codigo/Firmware/src/protocol.cpp.

export type PumpBlock = 'none' | 'reservoir_sensor' | 'reservoir_empty' | 'pump_fault';
export type FaultCode = 'none' | 'irrigation_ineffective' | 'pump_driver';

export type RefillBlock = 'none' | 'reservoir_sensor' | 'reservoir_full' | 'rain_empty' | 'refill_fault';
export type RefillFault = 'none' | 'refill_ineffective' | 'refill_driver';
export type SunState = 'manual' | 'tracking' | 'aligned' | 'dark' | 'saturated' | 'sensor_fault' | 'limit';

export interface Telemetry {
  type: 'telemetry';
  seq: number;
  uptimeS: number;
  soilHumidity: number | null;
  soilRaw: number | null;
  temperature: number | null;
  airHumidity: number | null;
  waterLevel: number | null;
  waterDistanceCm: number | null;
  pumpOn: boolean;
  pumpManual: boolean;
  pumpRemainingS: number;
  cooldownRemainingS: number;
  automaticMode: boolean;
  connectionStatus: boolean;
  pumpBlock: PumpBlock;
  fault: FaultCode;

  // ---- Reabastecimento com água da chuva (bomba 2). null = firmware antigo (sem esse recurso).
  refillOn: boolean;
  refillManual: boolean;
  refillRemainingS: number;
  refillAuto: boolean;
  rainWater: boolean | null;
  refillBlock: RefillBlock;
  refillFault: RefillFault;

  // ---- Seguidor solar. null = sem leitura / firmware sem o recurso.
  sunAngle: number | null;
  sunLight: number | null;
  sunLeft: number | null;
  sunRight: number | null;
  trackerAuto: boolean;
  sunState: SunState;
}

export interface DeviceConfig {
  type: 'config';
  soilDryPct: number;
  soilTargetPct: number;
  waterLowPct: number;
  waterBlockPct: number;
  maxRunS: number;
  manualRunS: number;
  cooldownS: number;
  soilRawDry: number;
  soilRawWet: number;
  tankEmptyCm: number;
  tankFullCm: number;
  automaticMode: boolean;

  // Reabastecimento e seguidor solar (valores padrão do firmware se ele for antigo e não enviar)
  refillStartPct: number;
  refillStopPct: number;
  refillMaxRunS: number;
  refillAuto: boolean;
  trackerAuto: boolean;
  trackerMinDeg: number;
  trackerMaxDeg: number;
  trackerDeadbandPct: number;
  trackerInvert: boolean;
}

export interface Ack {
  type: 'ack';
  id: number | null;
  command: string;
  ok: boolean;
  error?: string;
}

export interface PumpEventMessage {
  type: 'event';
  event: 'pump_started' | 'pump_stopped' | 'refill_started' | 'refill_stopped';
  manual: boolean;
  reason?: string;
}

export interface RemoteInfo {
  type: 'remote';
  enabled: boolean;
  wifiSsid: string;
  hasWifiPassword: boolean;
  mqttHost: string;
  mqttPort: number;
  mqttTls: boolean;
  mqttUser: string;
  hasMqttPassword: boolean;
  deviceId: string;
  wifiConnected: boolean;
  wifiRssi: number | null;
  ip: string;
  mqttConnected: boolean;
}

export type DeviceMessage = Telemetry | DeviceConfig | Ack | PumpEventMessage | RemoteInfo;

export interface RemotePatch {
  enabled?: boolean;
  wifiSsid?: string;
  wifiPassword?: string;
  mqttHost?: string;
  mqttPort?: number;
  mqttTls?: boolean;
  mqttUser?: string;
  mqttPassword?: string;
}

export type ConfigPatch = Partial<
  Pick<
    DeviceConfig,
    | 'soilDryPct' | 'soilTargetPct' | 'waterLowPct' | 'waterBlockPct' | 'maxRunS' | 'manualRunS' | 'cooldownS'
    | 'refillStartPct' | 'refillStopPct' | 'refillMaxRunS'
    | 'trackerMinDeg' | 'trackerMaxDeg' | 'trackerDeadbandPct' | 'trackerInvert'
  >
>;

export type CalibrationTarget = 'soil_dry' | 'soil_wet' | 'tank_empty' | 'tank_full';

export type Command =
  | { command: 'pump_on'; mode: 'manual'; duration_s?: number }
  | { command: 'pump_off' }
  | { command: 'set_mode'; mode: 'auto' | 'manual' }
  | { command: 'refill_on'; duration_s?: number }
  | { command: 'refill_off' }
  | { command: 'set_refill_mode'; mode: 'auto' | 'manual' }
  | { command: 'set_tracker'; mode?: 'auto' | 'manual'; angle?: number }
  | { command: 'set_config'; patch: ConfigPatch }
  | { command: 'calibrate'; target: CalibrationTarget; value?: number }
  | { command: 'set_remote'; patch: RemotePatch }
  | { command: 'get_remote' }
  | { command: 'get_config' }
  | { command: 'get_status' }
  | { command: 'reset_faults' };

export const LOCAL_ONLY_COMMANDS: ReadonlyArray<Command['command']> = [
  'set_config', 'calibrate', 'set_remote', 'get_remote', 'reset_faults',
];
