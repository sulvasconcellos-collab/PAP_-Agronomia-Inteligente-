import { base64FromText, textFromBase64 } from '../src/protocol/base64';
import { buildCommandLine, LineAssembler, parseMessage, splitIntoChunks } from '../src/protocol/codec';
import { DeviceSession } from '../src/protocol/session';

// Mesma linha que o firmware gera (copiada da saída de Codigo/Firmware/test/host)
const FIRMWARE_TELEMETRY =
  '{"type":"telemetry","seq":42,"uptime_s":1234,"soil_humidity":65,"soil_raw":2023,"temperature":24,"air_humidity":68,"water_level":75,"water_distance_cm":8.5,"pump_status":false,"pump_manual":false,"pump_remaining_s":0,"cooldown_remaining_s":0,"automatic_mode":true,"connection_status":true,"pump_block":"none","fault":"none"}';

describe('base64', () => {
  it.each(['', 'a', 'ab', 'abc', 'abcd', '{"command":"pump_on"}\n', FIRMWARE_TELEMETRY])('ida e volta: %p', (s) => {
    expect(textFromBase64(base64FromText(s))).toBe(s);
  });
  it('bate com o Buffer do Node', () => {
    const s = '{"id":7,"command":"pump_on","mode":"manual"}\n';
    expect(base64FromText(s)).toBe(Buffer.from(s, 'latin1').toString('base64'));
    expect(textFromBase64(Buffer.from(s, 'latin1').toString('base64'))).toBe(s);
  });
});

describe('LineAssembler / chunks', () => {
  it('remonta uma mensagem fatiada em pacotes de 20 bytes', () => {
    const a = new LineAssembler();
    const chunks = splitIntoChunks(FIRMWARE_TELEMETRY + '\n', 20);
    expect(chunks.length).toBeGreaterThan(10);
    const lines: string[] = [];
    chunks.forEach((c) => lines.push(...a.push(c)));
    expect(lines).toEqual([FIRMWARE_TELEMETRY]);
  });
  it('separa duas mensagens no mesmo pacote e guarda a sobra', () => {
    const a = new LineAssembler();
    expect(a.push('{"a":1}\n{"b":2}\n{"c"')).toEqual(['{"a":1}', '{"b":2}']);
    expect(a.push(':3}\r\n')).toEqual(['{"c":3}']);
  });
  it('descarta lixo gigante sem quebra de linha', () => {
    const a = new LineAssembler();
    a.push('x'.repeat(5000));
    expect(a.push('{"ok":1}\n')).toEqual(['{"ok":1}']);
  });
});

describe('parseMessage', () => {
  it('lê a telemetria real do firmware', () => {
    const m = parseMessage(FIRMWARE_TELEMETRY);
    expect(m).toMatchObject({
      type: 'telemetry', soilHumidity: 65, temperature: 24, airHumidity: 68, waterLevel: 75,
      pumpOn: false, automaticMode: true, connectionStatus: true, pumpBlock: 'none', fault: 'none',
    });
  });
  it('mantém null para sensores inválidos (nunca vira 0)', () => {
    const m = parseMessage(
      '{"type":"telemetry","soil_humidity":null,"temperature":null,"air_humidity":null,"water_level":null,"pump_status":false,"automatic_mode":true,"connection_status":true}',
    );
    expect(m).toMatchObject({ soilHumidity: null, temperature: null, airHumidity: null, waterLevel: null });
  });
  it('lê config, ack e evento', () => {
    const cfg = parseMessage('{"type":"config","soil_dry_pct":35,"soil_target_pct":60,"water_low_pct":25,"water_block_pct":10,"max_run_s":30,"manual_run_s":15,"cooldown_s":600,"soil_raw_dry":3200,"soil_raw_wet":1400,"tank_empty_cm":20,"tank_full_cm":4,"automatic_mode":true}');
    expect(cfg).toMatchObject({ type: 'config', soilDryPct: 35, waterBlockPct: 10, tankEmptyCm: 20 });
    expect(parseMessage('{"type":"ack","id":3,"command":"pump_on","ok":false,"error":"reservoir_empty"}'))
      .toEqual({ type: 'ack', id: 3, command: 'pump_on', ok: false, error: 'reservoir_empty' });
    expect(parseMessage('{"type":"ack","id":null,"command":"","ok":false,"error":"invalid_json"}'))
      .toMatchObject({ id: null, ok: false });
    expect(parseMessage('{"type":"event","event":"pump_stopped","manual":false,"reason":"target_reached"}'))
      .toEqual({ type: 'event', event: 'pump_stopped', manual: false, reason: 'target_reached' });
  });
  it('rejeita lixo', () => {
    for (const bad of ['', 'abc', '[1]', 'null', '{"type":"x"}', '{"type":"config","soil_dry_pct":1}', '{"type":"event","event":"boom"}'])
      expect(parseMessage(bad)).toBeNull();
  });
});

describe('buildCommandLine', () => {
  it('pump_on manual segue o exemplo da especificação (mais id)', () => {
    const line = buildCommandLine({ command: 'pump_on', mode: 'manual' }, 9);
    expect(line.endsWith('\n')).toBe(true);
    expect(JSON.parse(line)).toEqual({ id: 9, command: 'pump_on', mode: 'manual' });
  });
  it('set_config converte para snake_case e ignora undefined', () => {
    const o = JSON.parse(buildCommandLine({ command: 'set_config', patch: { soilDryPct: 30, cooldownS: 900, maxRunS: undefined } }, 1));
    expect(o).toEqual({ id: 1, command: 'set_config', soil_dry_pct: 30, cooldown_s: 900 });
  });
  it('calibrate, set_mode e simples', () => {
    expect(JSON.parse(buildCommandLine({ command: 'calibrate', target: 'soil_dry' }, 2))).toEqual({ id: 2, command: 'calibrate', target: 'soil_dry' });
    expect(JSON.parse(buildCommandLine({ command: 'calibrate', target: 'tank_full', value: 4.5 }, 2)).value).toBe(4.5);
    expect(JSON.parse(buildCommandLine({ command: 'set_mode', mode: 'auto' }, 3))).toEqual({ id: 3, command: 'set_mode', mode: 'auto' });
    expect(JSON.parse(buildCommandLine({ command: 'pump_off' }, 4))).toEqual({ id: 4, command: 'pump_off' });
    expect(JSON.parse(buildCommandLine({ command: 'reset_faults' }, 5))).toEqual({ id: 5, command: 'reset_faults' });
  });
  it('só gera ASCII (o enlace BLE trafega 1 caractere = 1 byte)', () => {
    const l = buildCommandLine({ command: 'set_config', patch: { soilDryPct: 30 } }, 1);
    expect(/^[\x20-\x7e\n]*$/.test(l)).toBe(true);
  });
});

describe('DeviceSession', () => {
  beforeEach(() => jest.useFakeTimers());
  afterEach(() => jest.useRealTimers());

  it('correlaciona ack por id, mesmo fatiado em pacotes', async () => {
    const written: string[] = [];
    const s = new DeviceSession({ write: async (t) => void written.push(t) });
    const p = s.sendCommand({ command: 'pump_on', mode: 'manual' });
    await Promise.resolve();
    const id = JSON.parse(written[0]).id;
    const ack = `{"type":"ack","id":${id},"command":"pump_on","ok":true}\n`;
    splitIntoChunks(ack, 7).forEach((c) => s.feed(c));
    await expect(p).resolves.toMatchObject({ ok: true, command: 'pump_on' });
  });
  it('entrega telemetria aos ouvintes e ignora linhas inválidas', () => {
    const s = new DeviceSession({ write: async () => {} });
    const got: string[] = [];
    s.onMessage((m) => got.push(m.type));
    s.feed('lixo\n' + FIRMWARE_TELEMETRY + '\n{"type":"zzz"}\n');
    expect(got).toEqual(['telemetry']);
  });
  it('rejeita por timeout quando o ESP32 não responde', async () => {
    const s = new DeviceSession({ write: async () => {} }, 3000);
    const p = s.sendCommand({ command: 'get_status' });
    jest.advanceTimersByTime(3001);
    await expect(p).rejects.toThrow('timeout');
  });
  it('rejeita quando a escrita falha e quando a sessão é resetada', async () => {
    const s = new DeviceSession({ write: async () => { throw new Error('x'); } });
    await expect(s.sendCommand({ command: 'pump_off' })).rejects.toThrow('not_connected');
    const s2 = new DeviceSession({ write: async () => {} });
    const p = s2.sendCommand({ command: 'pump_off' });
    s2.reset();
    await expect(p).rejects.toThrow('not_connected');
  });
});
