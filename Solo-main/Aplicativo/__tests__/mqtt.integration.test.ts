import { ChildProcessByStdio, spawn } from 'child_process';
import { Readable, Writable } from 'stream';
import fs from 'fs';
import path from 'path';
import readline from 'readline';
import WebSocket from 'ws';
import { LinkManager } from '../src/link/LinkManager';
import { MqttSettings, MqttTransport } from '../src/mqtt/MqttTransport';
import { DeviceSession } from '../src/protocol/session';
import { DeviceMessage, Telemetry } from '../src/protocol/types';

const SIM = path.resolve(__dirname, '../../Codigo/Firmware/test/host/build/sim');
const HELPER = path.resolve(__dirname, '../test-helpers/broker.mjs');
const available = fs.existsSync(SIM);
const suite = available ? describe : describe.skip;
if (!available) console.warn(`[integração MQTT] simulador não encontrado em ${SIM}; testes pulados. Rode run_tests.sh.`);

const ID = '0123456789abcdef';
jest.setTimeout(20000);

const until = async (cond: () => boolean, ms = 6000, what = 'condição') => {
  const t0 = Date.now();
  while (!cond()) {
    if (Date.now() - t0 > ms) throw new Error(`tempo esgotado esperando: ${what}`);
    await new Promise((r) => setTimeout(r, 20));
  }
};

suite('app <-> broker MQTT <-> firmware (simulador)', () => {
  let broker: ChildProcessByStdio<Writable, Readable, null>;
  let port = 0;
  let mqtt: MqttTransport;
  let session: DeviceSession;
  let messages: DeviceMessage[] = [];

  const settings = (over: Partial<MqttSettings> = {}): MqttSettings => ({
    host: '127.0.0.1', port, path: '/', tls: false, user: 'app', pass: 'segredo', deviceId: ID, ...over,
  });
  const ctl = (line: string) => broker.stdin.write(line + '\n');
  const lastTelemetry = () => [...messages].reverse().find((m): m is Telemetry => m.type === 'telemetry');
  const connect = async (over: Partial<MqttSettings> = {}) => {
    expect(mqtt.connect(settings(over))).toBeNull();
    await until(() => mqtt.getState() === 'connected', 6000, 'conexão MQTT');
  };

  beforeAll(async () => {
    (global as unknown as { WebSocket: unknown }).WebSocket = WebSocket;
    broker = spawn('node', [HELPER, SIM], { env: { ...process.env, DEVICE_ID: ID }, stdio: ['pipe', 'pipe', 'inherit'] });
    port = await new Promise<number>((resolve, reject) => {
      const t = setTimeout(() => reject(new Error('broker não iniciou')), 8000);
      readline.createInterface({ input: broker.stdout }).on('line', (l) => {
        const m = /^READY (\d+)$/.exec(l);
        if (m) { clearTimeout(t); resolve(parseInt(m[1], 10)); }
      });
    });
  });
  afterAll(() => { ctl('quit'); broker.kill(); });

  beforeEach(() => {
    messages = [];
    mqtt = new MqttTransport();
    session = new DeviceSession(mqtt, 3000);
    mqtt.onData((t) => session.feed(t));
    mqtt.onDisconnected(() => session.reset('not_connected'));
    session.onMessage((m) => messages.push(m));
    ctl('sim #set soil=50 water=80 temp=24 air=60');
    ctl('sim #physics off');
    ctl('sim {"command":"pump_off"}');
    ctl('sim #tick 7000');
  });
  afterEach(() => mqtt.disconnect());

  it('conecta com usuário/senha e recebe o status retido "online" do ESP32', async () => {
    await connect();
    await until(() => mqtt.getPresence() === 'online', 4000, 'presença online');
  });

  it('senha errada: não conecta, informa o erro e continua tentando (sem travar)', async () => {
    mqtt.connect(settings({ pass: 'errada' }));
    await until(() => mqtt.getLastError() !== null, 6000, 'erro de conexão');
    expect(mqtt.getState()).not.toBe('connected');
    await expect(mqtt.write('{"command":"pump_on"}\n')).rejects.toThrow('not_connected');
  });

  it('get_status devolve telemetria real com os campos da especificação', async () => {
    await connect();
    const ack = await session.sendCommand({ command: 'get_status' });
    expect(ack.ok).toBe(true);
    await until(() => !!lastTelemetry(), 4000, 'telemetria');
    expect(lastTelemetry()).toMatchObject({
      soilHumidity: 50, temperature: 24, airHumidity: 60, waterLevel: 80, pumpOn: false,
      automaticMode: true, connectionStatus: true, pumpBlock: 'none',
    });
  });

  it('rega remota: pump_on pelo MQTT liga a bomba e pump_off desliga', async () => {
    await connect();
    expect((await session.sendCommand({ command: 'pump_on', mode: 'manual' })).ok).toBe(true);
    await until(() => lastTelemetry()?.pumpOn === true, 4000, 'bomba ligada na telemetria');
    await until(
      () => messages.some((m) => m.type === 'event' && m.event === 'pump_started'),
      4000,
      'evento pump_started',
    );
    expect((await session.sendCommand({ command: 'pump_off' })).ok).toBe(true);
    await until(() => lastTelemetry()?.pumpOn === false, 4000, 'bomba desligada');
  });

  it('reservatório vazio bloqueia a rega remota (trava de segurança vale para o MQTT)', async () => {
    await connect();
    ctl('sim #set water=5');
    ctl('sim #tick 200');
    await session.sendCommand({ command: 'get_status' });
    await until(() => lastTelemetry()?.waterLevel === 5, 4000, 'nível baixo');
    const ack = await session.sendCommand({ command: 'pump_on', mode: 'manual' });
    expect(ack).toMatchObject({ ok: false, error: 'reservoir_empty' });
    expect(lastTelemetry()?.pumpOn).toBe(false);
  });

  it('segurança: configuração, calibração e credenciais são RECUSADAS vindas do MQTT (local_only)', async () => {
    await connect();
    const before = await session.sendCommand({ command: 'get_config' });
    expect(before.ok).toBe(true);
    await until(() => messages.some((m) => m.type === 'config'), 4000, 'config');
    const cfg0 = JSON.stringify([...messages].reverse().find((m) => m.type === 'config'));

    const attempts = [
      { command: 'set_config', patch: { soilDryPct: 10, soilTargetPct: 20 } },
      { command: 'calibrate', target: 'soil_dry', value: 3000 },
      { command: 'set_remote', patch: { enabled: true, wifiSsid: 'Invasor', mqttHost: 'evil.example.com' } },
      { command: 'get_remote' },
      { command: 'reset_faults' },
    ] as const;
    for (const a of attempts) {
      const ack = await session.sendCommand(a as never);
      expect(ack).toMatchObject({ ok: false, error: 'local_only' });
    }
    messages = [];
    await session.sendCommand({ command: 'get_config' });
    await until(() => messages.some((m) => m.type === 'config'), 4000, 'config');
    expect(JSON.stringify(messages.find((m) => m.type === 'config'))).toBe(cfg0);
    expect(messages.some((m) => m.type === 'remote')).toBe(false);
  });

  it('modo automático pode ser trocado remotamente', async () => {
    await connect();
    expect((await session.sendCommand({ command: 'set_mode', mode: 'manual' })).ok).toBe(true);
    await until(() => lastTelemetry()?.automaticMode === false, 4000, 'modo manual');
    expect((await session.sendCommand({ command: 'set_mode', mode: 'auto' })).ok).toBe(true);
    await until(() => lastTelemetry()?.automaticMode === true, 4000, 'modo automático');
  });

  it('presença "offline" (Last Will) é refletida no app', async () => {
    await connect();
    ctl('status offline');
    await until(() => mqtt.getPresence() === 'offline', 4000, 'offline');
    ctl('status online');
    await until(() => mqtt.getPresence() === 'online', 4000, 'online');
  });

  it('reconecta sozinho depois que o broker derruba a conexão', async () => {
    await connect();
    let drops = 0;
    mqtt.onDisconnected(() => drops++);
    ctl('drop');
    await until(() => drops > 0, 4000, 'queda detectada');
    await until(() => mqtt.getState() === 'connected', 8000, 'reconexão');
    expect((await session.sendCommand({ command: 'get_status' })).ok).toBe(true);
  });

  it('LinkManager em modo MQTT envia o comando pelo broker e recusa os locais', async () => {
    await connect();
    const bleSession = new DeviceSession({ write: async () => { throw new Error('sem ble'); } }, 200);
    const lm = new LinkManager({
      ble: { session: bleSession, isUp: () => false },
      mqtt: { session, isUp: () => mqtt.getState() === 'connected' && mqtt.getPresence() !== 'offline' },
    });
    lm.setMode('auto');
    await session.sendCommand({ command: 'get_status' });
    await until(() => lm.active() === 'mqtt', 4000, 'canal MQTT ativo');
    expect((await lm.sendCommand({ command: 'pump_on', mode: 'manual' })).ok).toBe(true);
    await expect(lm.sendCommand({ command: 'calibrate', target: 'soil_dry' })).rejects.toThrow('ble_required');
    lm.dispose();
  });
});
