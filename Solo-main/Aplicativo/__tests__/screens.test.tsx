import React from 'react';
import { act } from 'react';
import { createRoot } from 'test-renderer';
import { parseMessage } from '../src/protocol/codec';
import { DeviceConfig, Telemetry } from '../src/protocol/types';

const TEL =
  '{"type":"telemetry","seq":42,"uptime_s":1234,"soil_humidity":65,"soil_raw":2023,"temperature":24,"air_humidity":68,' +
  '"water_level":75,"water_distance_cm":8.5,"pump_status":false,"pump_manual":false,"pump_remaining_s":0,"cooldown_remaining_s":0,' +
  '"automatic_mode":true,"connection_status":true,"pump_block":"none","fault":"none","refill_status":false,"refill_manual":false,' +
  '"refill_remaining_s":0,"refill_auto":true,"rain_water":true,"refill_block":"none","refill_fault":"none","sun_angle":117,' +
  '"sun_light":62,"sun_left":58,"sun_right":65,"tracker_auto":false,"sun_state":"manual"}';
const OLD_TEL = TEL.replace(/,"refill_status".*$/, '}');
const CFG =
  '{"type":"config","soil_dry_pct":35,"soil_target_pct":60,"water_low_pct":25,"water_block_pct":10,"max_run_s":30,"manual_run_s":15,' +
  '"cooldown_s":600,"soil_raw_dry":3200,"soil_raw_wet":1400,"tank_empty_cm":20,"tank_full_cm":4,"automatic_mode":true,' +
  '"refill_start_pct":20,"refill_stop_pct":90,"refill_max_run_s":300,"refill_auto":true,"tracker_auto":false,"tracker_min_deg":20,' +
  '"tracker_max_deg":160,"tracker_deadband_pct":4,"tracker_invert":false}';

const calls: string[] = [];
let mockDevice: Record<string, unknown> = {};

jest.mock('../src/state/DeviceProvider', () => ({ useDevice: () => mockDevice }));
jest.mock('@expo/vector-icons', () => ({ MaterialCommunityIcons: () => null }));

function makeDevice(tel: string | null, over: Record<string, unknown> = {}) {
  const fn = (name: string) => async (...a: unknown[]) => { calls.push(`${name}(${a.join(',')})`); return true; };
  return {
    link: 'connected', deviceName: 'Domotica-ESP32', mqttState: 'idle', presence: 'unknown',
    mqttSettings: { host: '', port: 8884, path: '/mqtt', tls: true, user: '', pass: '', deviceId: '' }, mqttError: null,
    mode: 'auto', activeChannel: 'ble', dataChannel: 'ble',
    telemetry: tel ? (parseMessage(tel) as Telemetry) : null, config: parseMessage(CFG) as DeviceConfig, remote: null,
    lastUpdate: Date.now(), stale: false, live: true, notifications: [], unread: 0, osNotificationsAllowed: true,
    scanning: false, found: [], scanError: null, busy: false, toast: null,
    startScan: fn('startScan'), stopScan: fn('stopScan'), connectTo: fn('connectTo'), disconnect: fn('disconnect'),
    setMode: fn('setMode'), saveMqtt: fn('saveMqtt'), refreshRemote: fn('refreshRemote'), provisionRemote: fn('provisionRemote'),
    pumpOn: fn('pumpOn'), pumpOff: fn('pumpOff'), setAutomatic: fn('setAutomatic'),
    refillOn: fn('refillOn'), refillOff: fn('refillOff'), setRefillAuto: fn('setRefillAuto'),
    setTrackerAuto: fn('setTrackerAuto'), setTrackerAngle: fn('setTrackerAngle'),
    saveConfig: fn('saveConfig'), calibrate: fn('calibrate'), resetFaults: fn('resetFaults'),
    requestNotificationPermission: fn('requestNotificationPermission'), markAllRead: () => {}, clearHistory: () => {},
    ...over,
  };
}

const roots: ReturnType<typeof createRoot>[] = [];
async function render(el: React.ReactElement) {
  const root = createRoot();
  roots.push(root);
  await act(async () => { root.render(el); });
  return root;
}
function texts(root: ReturnType<typeof createRoot>): string {
  const out: string[] = [];
  const walk = (n: unknown) => {
    if (typeof n === 'string') { out.push(n); return; }
    const node = n as { props?: Record<string, unknown>; children?: unknown[] };
    const lbl = node.props?.accessibilityLabel;
    if (typeof lbl === 'string') out.push(lbl);
    node.children?.forEach(walk);
  };
  walk(root.container);
  return out.join(' | ');
}
async function press(root: ReturnType<typeof createRoot>, label: string) {
  const hits = root.container.queryAll((n) => (n.props as Record<string, unknown>)?.accessibilityLabel === label
    && typeof (n.props as Record<string, unknown>).onClick === 'function');
  if (!hits.length) throw new Error(`botão "${label}" não encontrado`);
  const ev = { nativeEvent: {}, stopPropagation() {}, preventDefault() {}, persist() {} };
  await act(async () => { (hits[0].props as { onClick: (e: unknown) => void }).onClick(ev); });
}

beforeEach(() => { calls.length = 0; });
afterEach(async () => {
  for (const r of roots.splice(0)) await act(async () => { r.unmount(); });
});

describe('tela principal', () => {
  const { Dashboard } = require('../src/ui/screens/Dashboard');
  const el = () => <Dashboard onOpenSettings={() => {}} onOpenAlerts={() => {}} />;

  it('mostra a caixa da chuva, o sol (ângulo e luz relativa) e o botão de reabastecer', async () => {
    mockDevice = makeDevice(TEL);
    const t = texts(await render(el()));
    expect(t).toContain('Nível da Água: 75%');
    expect(t).toContain('Caixa da chuva: com água');
    expect(t).toContain('Sol: 117° · luz 62%');
    expect(t).toContain('Reabastecer com água da chuva');
    expect(t).toContain('Regar Agora');
  });

  it('o botão de reabastecer liga a bomba 2; ligada, vira "Parar" e desliga', async () => {
    mockDevice = makeDevice(TEL);
    let root = await render(el());
    await press(root, 'Reabastecer com água da chuva');
    expect(calls).toEqual(['refillOn()']);

    calls.length = 0;
    mockDevice = makeDevice(TEL.replace('"refill_status":false', '"refill_status":true').replace('"refill_remaining_s":0', '"refill_remaining_s":200'));
    root = await render(el());
    expect(texts(root)).toContain('Parar reabastecimento');
    expect(texts(root)).toContain('Reabastecendo com água da chuva');
    await press(root, 'Parar reabastecimento');
    expect(calls).toEqual(['refillOff()']);
  });

  it('sem água na caixa da chuva: botão desabilitado com o motivo e aviso no status', async () => {
    mockDevice = makeDevice(TEL.replace('"rain_water":true', '"rain_water":false').replace('"water_level":75', '"water_level":12').replace('"refill_block":"none"', '"refill_block":"rain_empty"'));
    const root = await render(el());
    const t = texts(root);
    expect(t).toContain('Caixa da chuva: sem água');
    expect(t).toContain('Sem água na caixa da chuva');
    await expect(press(root, 'Sem água na caixa da chuva')).resolves.toBeUndefined();
    expect(calls).toEqual([]);
  });

  it('firmware antigo (sem boia e sem seguidor): as linhas e o botão novos não aparecem', async () => {
    mockDevice = makeDevice(OLD_TEL);
    const t = texts(await render(el()));
    expect(t).toContain('Nível da Água: 75%');
    expect(t).not.toContain('Caixa da chuva');
    expect(t).not.toContain('Sol:');
    expect(t).not.toContain('Reabastecer');
  });

  it('sem telemetria ainda: mostra "--" nas linhas novas, sem inventar valores', async () => {
    mockDevice = makeDevice(null, { live: false, lastUpdate: null });
    const t = texts(await render(el()));
    expect(t).toContain('Caixa da chuva: --');
    expect(t).toContain('Sol: --');
  });
});

describe('ajustes', () => {
  const { Settings } = require('../src/ui/screens/Settings');
  const el = () => <Settings onOpenScan={() => {}} onOpenAlerts={() => {}} />;

  it('mostra os cartões de reabastecimento e de seguidor solar, com a temperatura do DHT22', async () => {
    mockDevice = makeDevice(TEL);
    const t = texts(await render(el())).replace(/:\s+\|\s+/g, ': ');
    expect(t).toContain('Reabastecimento com água da chuva');
    expect(t).toContain('Caixa da chuva: com água');
    expect(t).toContain('Bomba 2: desligada');
    expect(t).toContain('Seguidor solar');
    expect(t).toContain('Servo: 117°');
    expect(t).toContain('Temperatura do ar: 24 °C');
    expect(t).toContain('Os LDR medem LUZ, não temperatura');
  });

  it('em modo manual o seguidor mostra o ajuste de ângulo e o toque envia o comando', async () => {
    mockDevice = makeDevice(TEL);
    const root = await render(el());
    expect(texts(root)).toContain('Ângulo do servo');
    await press(root, 'Aumentar Ângulo do servo');
    expect(calls).toEqual(['setTrackerAngle(122)']);
  });

  it('em modo automático não mostra o ajuste manual de ângulo', async () => {
    mockDevice = makeDevice(TEL.replace('"tracker_auto":false', '"tracker_auto":true'));
    expect(texts(await render(el()))).not.toContain('Ângulo do servo');
  });

  it('o ângulo manual respeita o curso configurado', async () => {
    mockDevice = makeDevice(TEL.replace('"sun_angle":117', '"sun_angle":158'));
    const root = await render(el());
    await press(root, 'Aumentar Ângulo do servo');
    expect(calls).toEqual(['setTrackerAngle(160)']);
  });

  it('firmware antigo: os cartões novos não aparecem', async () => {
    mockDevice = makeDevice(OLD_TEL);
    const t = texts(await render(el()));
    expect(t).not.toContain('Reabastecimento com água da chuva');
    expect(t).not.toContain('Seguidor solar');
    expect(t).toContain('Irrigação');
  });
});
