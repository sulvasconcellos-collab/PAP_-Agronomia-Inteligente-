// Enquadramento (linhas terminadas em '\n'), fatiamento por MTU, parse e montagem de comandos.
import {
  Ack,
  Command,
  DeviceConfig,
  DeviceMessage,
  FaultCode,
  PumpBlock,
  PumpEventMessage,
  RefillBlock,
  RefillFault,
  RemoteInfo,
  SunState,
  Telemetry,
} from './types';

export class LineAssembler {
  private buf = '';
  private static readonly MAX = 4096;

  push(text: string): string[] {
    this.buf += text;
    const lines: string[] = [];
    let i: number;
    while ((i = this.buf.indexOf('\n')) >= 0) {
      const line = this.buf.slice(0, i).trim();
      this.buf = this.buf.slice(i + 1);
      if (line) lines.push(line);
    }
    if (this.buf.length > LineAssembler.MAX) this.buf = '';
    return lines;
  }

  reset(): void {
    this.buf = '';
  }
}

export function splitIntoChunks(text: string, size: number): string[] {
  const n = Math.max(1, Math.floor(size));
  const out: string[] = [];
  for (let i = 0; i < text.length; i += n) out.push(text.slice(i, i + n));
  return out;
}

export function asciiJson(value: unknown): string {
  return JSON.stringify(value).replace(/[\u007f-\uffff]/g, (c) => '\\u' + c.charCodeAt(0).toString(16).padStart(4, '0'));
}

const str = (v: unknown): string => (typeof v === 'string' ? v : '');
const num = (v: unknown): number | null => (typeof v === 'number' && Number.isFinite(v) ? v : null);
const numOr = (v: unknown, d: number): number => num(v) ?? d;
const bool = (v: unknown): boolean => v === true;

const BLOCKS: PumpBlock[] = ['none', 'reservoir_sensor', 'reservoir_empty', 'pump_fault'];
const FAULTS: FaultCode[] = ['none', 'irrigation_ineffective', 'pump_driver'];
const REFILL_BLOCKS: RefillBlock[] = ['none', 'reservoir_sensor', 'reservoir_full', 'rain_empty', 'refill_fault'];
const REFILL_FAULTS: RefillFault[] = ['none', 'refill_ineffective', 'refill_driver'];
const SUN_STATES: SunState[] = ['manual', 'tracking', 'aligned', 'dark', 'saturated', 'sensor_fault', 'limit'];
const optBool = (v: unknown): boolean | null => (typeof v === 'boolean' ? v : null);

export function parseMessage(line: string): DeviceMessage | null {
  let o: Record<string, unknown>;
  try {
    const parsed = JSON.parse(line);
    if (parsed === null || typeof parsed !== 'object' || Array.isArray(parsed)) return null;
    o = parsed as Record<string, unknown>;
  } catch {
    return null;
  }

  switch (o.type) {
    case 'telemetry': {
      const block = BLOCKS.includes(o.pump_block as PumpBlock) ? (o.pump_block as PumpBlock) : 'none';
      const fault = FAULTS.includes(o.fault as FaultCode) ? (o.fault as FaultCode) : 'none';
      const t: Telemetry = {
        type: 'telemetry',
        seq: numOr(o.seq, 0),
        uptimeS: numOr(o.uptime_s, 0),
        soilHumidity: num(o.soil_humidity),
        soilRaw: num(o.soil_raw),
        temperature: num(o.temperature),
        airHumidity: num(o.air_humidity),
        waterLevel: num(o.water_level),
        waterDistanceCm: num(o.water_distance_cm),
        pumpOn: bool(o.pump_status),
        pumpManual: bool(o.pump_manual),
        pumpRemainingS: numOr(o.pump_remaining_s, 0),
        cooldownRemainingS: numOr(o.cooldown_remaining_s, 0),
        automaticMode: bool(o.automatic_mode),
        connectionStatus: bool(o.connection_status),
        pumpBlock: block,
        fault,
        refillOn: bool(o.refill_status),
        refillManual: bool(o.refill_manual),
        refillRemainingS: numOr(o.refill_remaining_s, 0),
        refillAuto: o.refill_auto === undefined ? true : bool(o.refill_auto),
        rainWater: optBool(o.rain_water),
        refillBlock: REFILL_BLOCKS.includes(o.refill_block as RefillBlock) ? (o.refill_block as RefillBlock) : 'none',
        refillFault: REFILL_FAULTS.includes(o.refill_fault as RefillFault) ? (o.refill_fault as RefillFault) : 'none',
        sunAngle: num(o.sun_angle),
        sunLight: num(o.sun_light),
        sunLeft: num(o.sun_left),
        sunRight: num(o.sun_right),
        trackerAuto: o.tracker_auto === undefined ? true : bool(o.tracker_auto),
        sunState: SUN_STATES.includes(o.sun_state as SunState) ? (o.sun_state as SunState) : 'manual',
      };
      return t;
    }
    case 'config': {
      const need = [
        'soil_dry_pct', 'soil_target_pct', 'water_low_pct', 'water_block_pct',
        'max_run_s', 'manual_run_s', 'cooldown_s', 'soil_raw_dry', 'soil_raw_wet',
        'tank_empty_cm', 'tank_full_cm',
      ];
      if (need.some((k) => num(o[k]) === null)) return null;
      const c: DeviceConfig = {
        type: 'config',
        soilDryPct: o.soil_dry_pct as number,
        soilTargetPct: o.soil_target_pct as number,
        waterLowPct: o.water_low_pct as number,
        waterBlockPct: o.water_block_pct as number,
        maxRunS: o.max_run_s as number,
        manualRunS: o.manual_run_s as number,
        cooldownS: o.cooldown_s as number,
        soilRawDry: o.soil_raw_dry as number,
        soilRawWet: o.soil_raw_wet as number,
        tankEmptyCm: o.tank_empty_cm as number,
        tankFullCm: o.tank_full_cm as number,
        automaticMode: bool(o.automatic_mode),
        // Chaves novas: um firmware antigo não as envia => valem os padrões do firmware.
        refillStartPct: numOr(o.refill_start_pct, 20),
        refillStopPct: numOr(o.refill_stop_pct, 90),
        refillMaxRunS: numOr(o.refill_max_run_s, 300),
        refillAuto: o.refill_auto === undefined ? true : bool(o.refill_auto),
        trackerAuto: o.tracker_auto === undefined ? true : bool(o.tracker_auto),
        trackerMinDeg: numOr(o.tracker_min_deg, 20),
        trackerMaxDeg: numOr(o.tracker_max_deg, 160),
        trackerDeadbandPct: numOr(o.tracker_deadband_pct, 4),
        trackerInvert: bool(o.tracker_invert),
      };
      return c;
    }
    case 'ack': {
      const a: Ack = {
        type: 'ack',
        id: num(o.id),
        command: typeof o.command === 'string' ? o.command : '',
        ok: bool(o.ok),
        error: typeof o.error === 'string' ? o.error : undefined,
      };
      return a;
    }
    case 'event': {
      if (
        o.event !== 'pump_started' && o.event !== 'pump_stopped' &&
        o.event !== 'refill_started' && o.event !== 'refill_stopped'
      ) return null;
      const e: PumpEventMessage = {
        type: 'event',
        event: o.event,
        manual: bool(o.manual),
        reason: typeof o.reason === 'string' ? o.reason : undefined,
      };
      return e;
    }
    case 'remote': {
      const r: RemoteInfo = {
        type: 'remote',
        enabled: bool(o.enabled),
        wifiSsid: str(o.wifi_ssid),
        hasWifiPassword: bool(o.has_wifi_password),
        mqttHost: str(o.mqtt_host),
        mqttPort: numOr(o.mqtt_port, 8883),
        mqttTls: bool(o.mqtt_tls),
        mqttUser: str(o.mqtt_user),
        hasMqttPassword: bool(o.has_mqtt_password),
        deviceId: str(o.device_id),
        wifiConnected: bool(o.wifi_connected),
        wifiRssi: num(o.wifi_rssi),
        ip: str(o.ip),
        mqttConnected: bool(o.mqtt_connected),
      };
      return r;
    }
    default:
      return null;
  }
}

export function buildCommandLine(cmd: Command, id: number): string {
  let body: Record<string, unknown>;
  switch (cmd.command) {
    case 'pump_on':
      body = { id, command: 'pump_on', mode: cmd.mode };
      if (cmd.duration_s !== undefined) body.duration_s = cmd.duration_s;
      break;
    case 'set_mode':
      body = { id, command: 'set_mode', mode: cmd.mode };
      break;
    case 'refill_on':
      body = { id, command: 'refill_on' };
      if (cmd.duration_s !== undefined) body.duration_s = cmd.duration_s;
      break;
    case 'set_refill_mode':
      body = { id, command: 'set_refill_mode', mode: cmd.mode };
      break;
    case 'set_tracker':
      body = { id, command: 'set_tracker' };
      if (cmd.mode !== undefined) body.mode = cmd.mode;
      if (cmd.angle !== undefined) body.angle = Math.round(cmd.angle);
      break;
    case 'set_config': {
      body = { id, command: 'set_config' };
      const map: Record<string, string> = {
        soilDryPct: 'soil_dry_pct', soilTargetPct: 'soil_target_pct', waterLowPct: 'water_low_pct',
        waterBlockPct: 'water_block_pct', maxRunS: 'max_run_s', manualRunS: 'manual_run_s', cooldownS: 'cooldown_s',
        refillStartPct: 'refill_start_pct', refillStopPct: 'refill_stop_pct', refillMaxRunS: 'refill_max_run_s',
        trackerMinDeg: 'tracker_min_deg', trackerMaxDeg: 'tracker_max_deg',
        trackerDeadbandPct: 'tracker_deadband_pct', trackerInvert: 'tracker_invert',
      };
      for (const [k, v] of Object.entries(cmd.patch)) {
        if (v !== undefined && map[k]) body[map[k]] = v;
      }
      break;
    }
    case 'calibrate':
      body = { id, command: 'calibrate', target: cmd.target };
      if (cmd.value !== undefined) body.value = cmd.value;
      break;
    case 'set_remote': {
      body = { id, command: 'set_remote' };
      const map: Record<string, string> = {
        enabled: 'enabled', wifiSsid: 'wifi_ssid', wifiPassword: 'wifi_password', mqttHost: 'mqtt_host',
        mqttPort: 'mqtt_port', mqttTls: 'mqtt_tls', mqttUser: 'mqtt_user', mqttPassword: 'mqtt_password',
      };
      for (const [k, v] of Object.entries(cmd.patch)) {
        if (v !== undefined && map[k]) body[map[k]] = v;
      }
      break;
    }
    default:
      body = { id, command: cmd.command };
  }
  return asciiJson(body) + '\n';
}
