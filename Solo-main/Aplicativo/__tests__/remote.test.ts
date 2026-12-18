// Protocolo de Wi-Fi/MQTT, escolha de canal (LinkManager) e validações do transporte MQTT.
import { LinkManager, STALE_MS } from '../src/link/LinkManager';
import { asciiJson, buildCommandLine, parseMessage } from '../src/protocol/codec';
import { DeviceSession } from '../src/protocol/session';
import { describeError } from '../src/protocol/texts';
import { Command, RemoteInfo, Telemetry } from '../src/protocol/types';
import { DEFAULT_MQTT_SETTINGS, topicsFor, validateMqttSettings } from '../src/mqtt/MqttTransport';

describe('codec: Wi-Fi/MQTT', () => {
  it('interpreta a mensagem "remote" sem senhas', () => {
    const line = JSON.stringify({
      type: 'remote', enabled: true, wifi_ssid: 'Casa', has_wifi_password: true, mqtt_host: 'b.exemplo.com',
      mqtt_port: 8883, mqtt_tls: true, mqtt_user: 'u', has_mqtt_password: true, device_id: '0123456789abcdef',
      wifi_connected: true, wifi_rssi: -61, ip: '192.168.0.42', mqtt_connected: false,
    });
    const m = parseMessage(line) as RemoteInfo;
    expect(m).toMatchObject({
      type: 'remote', enabled: true, wifiSsid: 'Casa', hasWifiPassword: true, mqttHost: 'b.exemplo.com', mqttPort: 8883,
      mqttTls: true, mqttUser: 'u', hasMqttPassword: true, deviceId: '0123456789abcdef', wifiConnected: true,
      wifiRssi: -61, ip: '192.168.0.42', mqttConnected: false,
    });
    expect(JSON.stringify(m)).not.toMatch(/password"?:"/i);
  });

  it('rssi nulo quando o Wi-Fi está desconectado', () => {
    const m = parseMessage('{"type":"remote","wifi_connected":false,"wifi_rssi":null}') as RemoteInfo;
    expect(m.wifiRssi).toBeNull();
  });

  it('monta set_remote com os nomes de campo do firmware', () => {
    const line = buildCommandLine(
      { command: 'set_remote', patch: { enabled: true, wifiSsid: 'Casa', wifiPassword: '12345678', mqttHost: 'b.com', mqttPort: 8883, mqttTls: true, mqttUser: 'u', mqttPassword: 'p' } },
      5,
    );
    expect(line.endsWith('\n')).toBe(true);
    expect(JSON.parse(line)).toEqual({
      id: 5, command: 'set_remote', enabled: true, wifi_ssid: 'Casa', wifi_password: '12345678', mqtt_host: 'b.com',
      mqtt_port: 8883, mqtt_tls: true, mqtt_user: 'u', mqtt_password: 'p',
    });
  });

  it('só envia os campos informados (senha ausente = manter a atual)', () => {
    const body = JSON.parse(buildCommandLine({ command: 'set_remote', patch: { enabled: true, wifiSsid: 'X' } }, 1));
    expect(body).toEqual({ id: 1, command: 'set_remote', enabled: true, wifi_ssid: 'X' });
    expect('wifi_password' in body).toBe(false);
  });

  it('escapa caracteres fora de ASCII (BLE conta 1 caractere = 1 byte)', () => {
    const line = buildCommandLine({ command: 'set_remote', patch: { wifiSsid: 'Café ☕', wifiPassword: 'sénha-ção' } }, 2);
    // eslint-disable-next-line no-control-regex
    expect(/^[\x00-\x7f]*$/.test(line)).toBe(true);
    expect(JSON.parse(line).wifi_ssid).toBe('Café ☕');
    expect(asciiJson('ã')).toBe('"\\u00e3"');
  });

  it('cada linha de provisionamento cabe nos 320 bytes do firmware, mesmo no pior caso', () => {
    const wifi = buildCommandLine({ command: 'set_remote', patch: { enabled: true, wifiSsid: 'A'.repeat(32), wifiPassword: 'p'.repeat(63) } }, 2147483000);
    const mqtt = buildCommandLine({
      command: 'set_remote',
      patch: { mqttHost: 'h'.repeat(64), mqttPort: 65535, mqttTls: true, mqttUser: 'u'.repeat(32), mqttPassword: 'p'.repeat(64) },
    }, 2147483000);
    expect(wifi.length).toBeLessThan(320);
    expect(mqtt.length).toBeLessThan(320);
  });

  it('get_remote e textos de erro novos', () => {
    expect(JSON.parse(buildCommandLine({ command: 'get_remote' }, 3))).toEqual({ id: 3, command: 'get_remote' });
    expect(describeError('local_only')).toMatch(/Bluetooth/);
    expect(describeError('wifi_password_too_short')).toMatch(/8 a 63/);
    expect(describeError('ble_required')).toMatch(/Bluetooth/);
  });
});

describe('MQTT: validação e tópicos', () => {
  const ok = { ...DEFAULT_MQTT_SETTINGS, host: 'abc.s1.eu.hivemq.cloud', deviceId: '0123456789abcdef' };
  it('aceita configuração válida', () => expect(validateMqttSettings(ok)).toBeNull());
  it('rejeita host, porta, caminho e id inválidos', () => {
    expect(validateMqttSettings({ ...ok, host: '' })).toMatch(/Endereço/);
    expect(validateMqttSettings({ ...ok, host: 'a b' })).toMatch(/Endereço/);
    expect(validateMqttSettings({ ...ok, host: 'a.com/../x' })).toMatch(/Endereço/);
    expect(validateMqttSettings({ ...ok, port: 0 })).toMatch(/Porta/);
    expect(validateMqttSettings({ ...ok, port: 70000 })).toMatch(/Porta/);
    expect(validateMqttSettings({ ...ok, path: 'mqtt' })).toMatch(/\//);
    expect(validateMqttSettings({ ...ok, deviceId: 'XYZ' })).toMatch(/ID/);
    expect(validateMqttSettings({ ...ok, deviceId: '#' })).toMatch(/ID/);
    expect(validateMqttSettings({ ...ok, deviceId: '0123456789ABCDEF' })).toMatch(/ID/);
  });
  it('tópicos seguem o firmware (config.h: domotica/<id>/...)', () => {
    expect(topicsFor('0123456789abcdef')).toEqual({
      base: 'domotica/0123456789abcdef', cmd: 'domotica/0123456789abcdef/cmd', telemetry: 'domotica/0123456789abcdef/telemetry',
      resp: 'domotica/0123456789abcdef/resp', status: 'domotica/0123456789abcdef/status',
    });
  });
});

// -------------------------------------------------------------------------------------------- LinkManager
function fakeLink() {
  const sent: string[] = [];
  let up = false;
  const session = new DeviceSession({ write: async (t) => { sent.push(t); } }, 200);
  return {
    sent, session,
    link: { session, isUp: () => up },
    setUp: (v: boolean) => { up = v; },
    ackLast: (extra?: object) => {
      const id = JSON.parse(sent[sent.length - 1]).id;
      session.feed(JSON.stringify({ type: 'ack', id, command: 'x', ok: true, ...extra }) + '\n');
    },
    telemetry: (seq: number, uptime = seq, over: object = {}) =>
      session.feed(JSON.stringify({ type: 'telemetry', seq, uptime_s: uptime, soil_humidity: 40, ...over }) + '\n'),
  };
}

describe('LinkManager', () => {
  let clock = 1_000_000;
  const mk = () => {
    const ble = fakeLink(), mqtt = fakeLink();
    const lm = new LinkManager({ ble: ble.link, mqtt: mqtt.link }, () => clock);
    return { ble, mqtt, lm };
  };
  beforeEach(() => { clock = 1_000_000; });

  it('sem nenhum canal: falha com not_connected', async () => {
    const { lm } = mk();
    await expect(lm.sendCommand({ command: 'pump_on', mode: 'manual' })).rejects.toThrow('not_connected');
    expect(lm.active()).toBeNull();
    expect(lm.live()).toBe(false);
  });

  it('automático prefere o Bluetooth quando chega telemetria por ele', async () => {
    const { ble, mqtt, lm } = mk();
    ble.setUp(true); mqtt.setUp(true);
    ble.telemetry(1); mqtt.telemetry(2);
    expect(lm.active()).toBe('ble');
    const p = lm.sendCommand({ command: 'pump_on', mode: 'manual' });
    ble.ackLast();
    await expect(p).resolves.toMatchObject({ ok: true });
    expect(mqtt.sent).toHaveLength(0);
  });

  it('automático passa para o MQTT quando a telemetria do Bluetooth para', async () => {
    const { ble, mqtt, lm } = mk();
    ble.setUp(true); mqtt.setUp(true);
    ble.telemetry(1);
    clock += STALE_MS.ble + 1000;
    mqtt.telemetry(2);
    expect(lm.active()).toBe('mqtt');
    const p = lm.sendCommand({ command: 'pump_off' });
    mqtt.ackLast();
    await expect(p).resolves.toMatchObject({ ok: true });
    expect(ble.sent).toHaveLength(0);
  });

  it('automático usa o MQTT quando o Bluetooth está desconectado', () => {
    const { mqtt, lm } = mk();
    mqtt.setUp(true); mqtt.telemetry(1);
    expect(lm.active()).toBe('mqtt');
    expect(lm.dataChannel()).toBe('mqtt');
  });

  it('modos forçados nunca usam o outro canal', async () => {
    const { ble, mqtt, lm } = mk();
    ble.setUp(true); mqtt.setUp(true); mqtt.telemetry(1); ble.telemetry(2);
    lm.setMode('mqtt');
    expect(lm.active()).toBe('mqtt');
    lm.setMode('ble');
    expect(lm.active()).toBe('ble');
    mqtt.setUp(true); ble.setUp(false);
    await expect(lm.sendCommand({ command: 'pump_on', mode: 'manual' })).rejects.toThrow('not_connected');
    expect(mqtt.sent).toHaveLength(0);
  });

  it('comandos locais só vão por Bluetooth (nunca pelo MQTT), com erro claro', async () => {
    const { ble, mqtt, lm } = mk();
    mqtt.setUp(true); mqtt.telemetry(1);
    const local: Command[] = [
      { command: 'set_config', patch: { soilDryPct: 30 } },
      { command: 'calibrate', target: 'soil_dry' },
      { command: 'set_remote', patch: { enabled: true } },
      { command: 'get_remote' },
      { command: 'reset_faults' },
    ];
    for (const c of local) await expect(lm.sendCommand(c)).rejects.toThrow('ble_required');
    expect(mqtt.sent).toHaveLength(0);

    ble.setUp(true);
    const p = lm.sendCommand({ command: 'set_remote', patch: { enabled: true } });
    ble.ackLast();
    await expect(p).resolves.toMatchObject({ ok: true });
    expect(mqtt.sent).toHaveLength(0);
  });

  it('no automático, se o canal escolhido falha por timeout, tenta o outro (comandos idempotentes)', async () => {
    const { ble, mqtt, lm } = mk();
    ble.setUp(true); mqtt.setUp(true);
    ble.telemetry(1);
    const p = lm.sendCommand({ command: 'pump_on', mode: 'manual' });
    // BLE não responde; depois de 200 ms o app tenta pelo MQTT
    await new Promise((r) => setTimeout(r, 260));
    expect(mqtt.sent).toHaveLength(1);
    mqtt.ackLast();
    await expect(p).resolves.toMatchObject({ ok: true });
  });

  it('descarta telemetria repetida/atrasada entre canais, mas aceita após reinício do ESP32', () => {
    const { ble, mqtt, lm } = mk();
    const seen: number[] = [];
    lm.onMessage((m) => { if (m.type === 'telemetry') seen.push((m as Telemetry).seq); });
    ble.telemetry(10, 100); mqtt.telemetry(10, 100); mqtt.telemetry(9, 98); mqtt.telemetry(11, 105); ble.telemetry(12, 110);
    expect(seen).toEqual([10, 11, 12]);
    ble.telemetry(1, 2);
    expect(seen).toEqual([10, 11, 12, 1]);
  });

  it('live() reflete o modo e a frescura da telemetria', () => {
    const { ble, mqtt, lm } = mk();
    ble.setUp(true); ble.telemetry(1);
    expect(lm.live()).toBe(true);
    lm.setMode('mqtt');
    expect(lm.live()).toBe(false);
    lm.setMode('auto');
    clock += STALE_MS.ble + 1;
    expect(lm.live()).toBe(false);
    mqtt.setUp(true); mqtt.telemetry(2);
    expect(lm.live()).toBe(true);
  });
});
