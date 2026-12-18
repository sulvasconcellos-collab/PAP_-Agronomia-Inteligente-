import { ChildProcessWithoutNullStreams, spawn } from 'child_process';
import fs from 'fs';
import path from 'path';
import { evaluate, EngineState, INITIAL_ENGINE_STATE, AppNotification } from '../src/notifications/engine';
import { DeviceSession } from '../src/protocol/session';
import { describeError, refillButton } from '../src/protocol/texts';
import { DeviceConfig, DeviceMessage, Telemetry } from '../src/protocol/types';

const SIM = path.resolve(__dirname, '../../Codigo/Firmware/test/host/build/sim');
const available = fs.existsSync(SIM);
const suite = available ? describe : describe.skip;
if (!available) console.warn(`[integração] simulador não encontrado em ${SIM}; testes pulados. Rode run_tests.sh.`);

class FirmwareSim {
  child: ChildProcessWithoutNullStreams;
  session: DeviceSession;
  messages: DeviceMessage[] = [];
  private raw = '';
  private waiters: (() => void)[] = [];

  constructor() {
    this.child = spawn(SIM);
    this.session = new DeviceSession({ write: (t) => this.send(t) }, 3000);
    this.session.onMessage((m) => this.messages.push(m));
    this.child.stdout.setEncoding('latin1');
    this.child.stdout.on('data', (data: string) => {
      // 1) entrega ao app em fatias aleatórias (1–23 bytes), como o BLE faria
      for (let i = 0; i < data.length; ) {
        const n = 1 + Math.floor(Math.random() * 23);
        this.session.feed(data.slice(i, i + n));
        i += n;
      }
      // 2) conta os "#ok" que sinalizam fim de processamento de cada linha enviada
      this.raw += data;
      let k: number;
      while ((k = this.raw.indexOf('\n')) >= 0) {
        const line = this.raw.slice(0, k);
        this.raw = this.raw.slice(k + 1);
        if (line === '#ok') this.waiters.shift()?.();
      }
    });
  }

  send(text: string): Promise<void> {
    return new Promise((resolve) => {
      this.waiters.push(resolve);
      this.child.stdin.write(text.endsWith('\n') ? text : text + '\n');
    });
  }
  ctl(line: string) { return this.send(line); }

  async cmd(c: Parameters<DeviceSession['sendCommand']>[0]) {
    const ack = await this.session.sendCommand(c);
    await this.ctl('#set');
    return ack;
  }

  telemetry(): Telemetry {
    const all = this.messages.filter((m): m is Telemetry => m.type === 'telemetry');
    return all[all.length - 1];
  }
  config(): DeviceConfig {
    const all = this.messages.filter((m): m is DeviceConfig => m.type === 'config');
    return all[all.length - 1];
  }
  events() { return this.messages.filter((m) => m.type === 'event'); }
  close() { this.child.stdin.end(); this.child.kill(); }
}

suite('app <-> firmware (simulador com o código real do firmware)', () => {
  let fw: FirmwareSim;
  beforeEach(() => { fw = new FirmwareSim(); });
  afterEach(() => fw.close());

  it('get_config devolve os padrões do firmware', async () => {
    const ack = await fw.cmd({ command: 'get_config' });
    expect(ack.ok).toBe(true);
    await fw.ctl('#set');
    expect(fw.config()).toMatchObject({ soilDryPct: 35, soilTargetPct: 60, waterLowPct: 25, waterBlockPct: 10, maxRunS: 30 });
  });

  it('recebe telemetria real com os campos do exemplo da especificação', async () => {
    await fw.ctl('#set soil=65 temp=24 air=68 water=75');
    await fw.cmd({ command: 'get_status' });
    expect(fw.telemetry()).toMatchObject({
      soilHumidity: 65, temperature: 24, airHumidity: 68, waterLevel: 75,
      pumpOn: false, automaticMode: true, connectionStatus: true, pumpBlock: 'none', fault: 'none',
    });
  });

  it('irrigação manual: liga, confirma e desliga', async () => {
    await fw.ctl('#set soil=50 water=80');
    const on = await fw.cmd({ command: 'pump_on', mode: 'manual' });
    expect(on.ok).toBe(true);
    expect(fw.telemetry().pumpOn).toBe(true);
    expect(fw.telemetry().pumpManual).toBe(true);
    expect(fw.events().some((e) => e.type === 'event' && e.event === 'pump_started')).toBe(true);

    const off = await fw.cmd({ command: 'pump_off' });
    expect(off.ok).toBe(true);
    expect(fw.telemetry().pumpOn).toBe(false);
  });

  it('bomba bloqueada com reservatório vazio: ack de erro com texto em português', async () => {
    await fw.ctl('#set soil=50 water=5');
    const ack = await fw.cmd({ command: 'pump_on', mode: 'manual' });
    expect(ack.ok).toBe(false);
    expect(ack.error).toBe('reservoir_empty');
    expect(describeError(ack.error)).toMatch(/Reservatório vazio/);
    await fw.cmd({ command: 'get_status' });
    expect(fw.telemetry().pumpOn).toBe(false);
    expect(fw.telemetry().pumpBlock).toBe('reservoir_empty');
  });

  it('bomba bloqueada com sensor do reservatório sem leitura (falha segura)', async () => {
    await fw.ctl('#set water=none');
    const ack = await fw.cmd({ command: 'pump_on', mode: 'manual' });
    expect(ack).toMatchObject({ ok: false, error: 'reservoir_sensor_fault' });
    await fw.cmd({ command: 'get_status' });
    expect(fw.telemetry().waterLevel).toBeNull();
    expect(fw.telemetry().pumpBlock).toBe('reservoir_sensor');
  });

  it('modo automático: solo seco liga a bomba e ela desliga ao atingir a umidade alvo', async () => {
    await fw.ctl('#set soil=20 water=90');
    await fw.ctl('#physics on');
    await fw.ctl('#tick 11000');
    expect(fw.events().some((e) => e.type === 'event' && e.event === 'pump_started' && !e.manual)).toBe(true);

    await fw.ctl('#tick 29000');
    const stop = fw.events().filter((e) => e.type === 'event' && e.event === 'pump_stopped').pop();
    // 20% + 1%/s => chega em 60% em 40 s; o limite do ciclo é 30 s, então para por tempo máximo
    expect(stop).toMatchObject({ reason: 'timeout' });
    await fw.cmd({ command: 'get_status' });
    expect(fw.telemetry().pumpOn).toBe(false);
    expect(fw.telemetry().soilHumidity).toBeGreaterThan(20);
    expect(fw.telemetry().cooldownRemainingS).toBeGreaterThan(0);
  });

  it('modo manual: o automático não liga sozinho', async () => {
    expect((await fw.cmd({ command: 'set_mode', mode: 'manual' })).ok).toBe(true);
    await fw.ctl('#set soil=5 water=90');
    await fw.ctl('#tick 20000');
    await fw.cmd({ command: 'get_status' });
    expect(fw.telemetry().pumpOn).toBe(false);
    expect(fw.telemetry().automaticMode).toBe(false);
  });

  it('set_config: aplica valores válidos e recusa combinações inseguras', async () => {
    const ok = await fw.cmd({ command: 'set_config', patch: { soilDryPct: 40, soilTargetPct: 70 } });
    expect(ok.ok).toBe(true);
    expect(fw.config()).toMatchObject({ soilDryPct: 40, soilTargetPct: 70 });

    const bad = await fw.cmd({ command: 'set_config', patch: { waterBlockPct: 30 } });
    expect(bad).toMatchObject({ ok: false, error: 'invalid_water_thresholds' });
    await fw.cmd({ command: 'get_config' });
    expect(fw.config().waterBlockPct).toBe(10);
  });

  it('calibração por captura usa a leitura atual do sensor', async () => {
    await fw.cmd({ command: 'get_config' });
    const defaultDry = fw.config().soilRawDry;
    await fw.ctl('#set soil=0');
    expect((await fw.cmd({ command: 'calibrate', target: 'soil_dry' })).ok).toBe(true);
    expect(fw.config().soilRawDry).toBe(defaultDry);
    await fw.ctl('#set soil=none');
    const ack = await fw.cmd({ command: 'calibrate', target: 'soil_dry' });
    expect(ack).toMatchObject({ ok: false, error: 'sensor_unavailable' });
  });

  it('perda do app durante rega manual desliga a bomba', async () => {
    await fw.cmd({ command: 'pump_on', mode: 'manual', duration_s: 25 });
    expect(fw.telemetry().pumpOn).toBe(true);
    await fw.ctl('#disconnect');
    const stop = fw.events().filter((e) => e.type === 'event' && e.event === 'pump_stopped').pop();
    expect(stop).toMatchObject({ reason: 'client_disconnected' });
  });

  it('o app continua funcionando após desconexão e reconexão (sessão reiniciada)', async () => {
    await fw.cmd({ command: 'get_status' });
    fw.session.reset();
    const pending = fw.session.sendCommand({ command: 'get_status' });
    fw.session.reset();
    await expect(pending).rejects.toThrow('not_connected');
    // reconecta: o firmware segue ativo e responde normalmente
    const ack = await fw.cmd({ command: 'get_config' });
    expect(ack.ok).toBe(true);
  });

  it('notificações geradas a partir de telemetria real, sem repetição', async () => {
    const got: AppNotification[] = [];
    let st: EngineState = INITIAL_ENGINE_STATE;
    const poll = async () => {
      await fw.cmd({ command: 'get_status' });
      const r = evaluate(st, fw.telemetry(), fw.config(), Date.now());
      st = r.state;
      got.push(...r.notifications);
    };
    await fw.cmd({ command: 'get_config' });

    await fw.ctl('#set soil=20 water=80');
    for (let i = 0; i < 5; i++) await poll();
    expect(got.map((n) => n.level)).toEqual(['ALERTA']);
    expect(got[0].message).toBe('A terra está seca! É necessário irrigar.');

    await fw.ctl('#set soil=70');
    for (let i = 0; i < 3; i++) await poll();
    expect(got.map((n) => n.level)).toEqual(['ALERTA', 'INFORMAÇÃO']);
    expect(got[1].message).toBe('A humidade da plantação está adequada.');

    await fw.ctl('#set water=12');
    for (let i = 0; i < 3; i++) await poll();
    expect(got.map((n) => n.level)).toEqual(['ALERTA', 'INFORMAÇÃO', 'ATENÇÃO']);
    expect(got[2].message).toBe('O reservatório está com pouca água.');

    await fw.ctl('#set soil=none');
    for (let i = 0; i < 3; i++) await poll();
    expect(got).toHaveLength(3);
  });

  it('reabastecimento manual: liga, informa a boia e desliga', async () => {
    await fw.ctl('#set water=40 rain=1');
    await fw.cmd({ command: 'get_status' });
    expect(fw.telemetry()).toMatchObject({ rainWater: true, refillOn: false, refillBlock: 'none', refillAuto: true });

    const on = await fw.cmd({ command: 'refill_on' });
    expect(on.ok).toBe(true);
    expect(fw.telemetry()).toMatchObject({ refillOn: true, refillManual: true });
    expect(fw.telemetry().refillRemainingS).toBeGreaterThan(0);
    expect(fw.events().some((e) => e.type === 'event' && e.event === 'refill_started' && e.manual)).toBe(true);

    expect((await fw.cmd({ command: 'refill_off' })).ok).toBe(true);
    expect(fw.telemetry().refillOn).toBe(false);
    const stop = fw.events().filter((e) => e.type === 'event' && e.event === 'refill_stopped').pop();
    expect(stop).toMatchObject({ reason: 'user' });
  });

  it('sem água na caixa da chuva a bomba 2 não liga (erro em português) e o app é avisado', async () => {
    await fw.ctl('#set water=8 rain=0');
    const ack = await fw.cmd({ command: 'refill_on' });
    expect(ack).toMatchObject({ ok: false, error: 'rain_empty' });
    expect(describeError(ack.error)).toMatch(/caixa da chuva/);
    await fw.cmd({ command: 'get_status' });
    expect(fw.telemetry()).toMatchObject({ refillOn: false, rainWater: false, refillBlock: 'rain_empty' });
    expect(refillButton(fw.telemetry(), true, false)).toMatchObject({ disabled: true, label: 'Sem água na caixa da chuva' });
  });

  it('reservatório já cheio: refill_on recusa; sensor sem leitura: recusa (falha segura)', async () => {
    await fw.ctl('#set water=95 rain=1');
    expect(await fw.cmd({ command: 'refill_on' })).toMatchObject({ ok: false, error: 'already_full' });
    await fw.ctl('#set water=none');
    expect(await fw.cmd({ command: 'refill_on' })).toMatchObject({ ok: false, error: 'reservoir_sensor_fault' });
    await fw.cmd({ command: 'get_status' });
    expect(fw.telemetry().refillBlock).toBe('reservoir_sensor');
  });

  it('modo automático: reservatório vazio liga a bomba 2 sozinha e ela para ao encher', async () => {
    await fw.ctl('#set soil=60 water=15 rain=1');
    await fw.ctl('#physics on');
    await fw.ctl('#tick 11000');
    expect(fw.events().some((e) => e.type === 'event' && e.event === 'refill_started' && !e.manual)).toBe(true);
    await fw.ctl('#tick 120000');
    const stop = fw.events().filter((e) => e.type === 'event' && e.event === 'refill_stopped').pop();
    expect(stop).toMatchObject({ reason: 'full' });
    await fw.cmd({ command: 'get_status' });
    expect(fw.telemetry().refillOn).toBe(false);
    expect(fw.telemetry().waterLevel).toBeGreaterThanOrEqual(90);
  });

  it('a chuva acaba durante o reabastecimento: a bomba 2 desliga na hora', async () => {
    await fw.ctl('#set soil=60 water=15 rain=1');
    await fw.ctl('#tick 11000');
    expect(fw.events().some((e) => e.type === 'event' && e.event === 'refill_started')).toBe(true);
    await fw.ctl('#set rain=0');
    await fw.ctl('#tick 200');
    const stop = fw.events().filter((e) => e.type === 'event' && e.event === 'refill_stopped').pop();
    expect(stop).toMatchObject({ reason: 'rain_empty' });
    await fw.cmd({ command: 'get_status' });
    expect(fw.telemetry()).toMatchObject({ refillOn: false, rainWater: false });
  });

  it('modo manual do reabastecimento: não liga sozinho', async () => {
    expect((await fw.cmd({ command: 'set_refill_mode', mode: 'manual' })).ok).toBe(true);
    expect(fw.config().refillAuto).toBe(false);
    await fw.ctl('#set soil=60 water=5 rain=1');
    await fw.ctl('#tick 30000');
    await fw.cmd({ command: 'get_status' });
    expect(fw.telemetry()).toMatchObject({ refillOn: false, refillAuto: false });
  });

  it('o aplicativo detecta "reservatório vazio" e "sem água de chuva" a partir da telemetria real', async () => {
    await fw.cmd({ command: 'get_config' });
    const got: AppNotification[] = [];
    let st: EngineState = INITIAL_ENGINE_STATE;
    const poll = async () => {
      await fw.cmd({ command: 'get_status' });
      const r = evaluate(st, fw.telemetry(), fw.config(), Date.now());
      st = r.state;
      got.push(...r.notifications);
    };
    const waterKinds = () => got.map((n) => n.kind).filter((k) => k !== 'soil_ok' && k !== 'soil_dry').sort();
    await fw.ctl('#set soil=60 water=80 rain=1');
    await poll();
    expect(waterKinds()).toEqual([]);

    await fw.ctl('#set water=5 rain=0');
    for (let i = 0; i < 4; i++) await poll();
    expect(waterKinds()).toEqual(['rain_empty', 'water_empty', 'water_low']);
    expect(got.find((n) => n.kind === 'water_empty')).toMatchObject({ level: 'ALERTA' });
  });

  it('set_config do reabastecimento: aplica o válido e recusa o inseguro', async () => {
    const ok = await fw.cmd({ command: 'set_config', patch: { refillStartPct: 15, refillStopPct: 80, refillMaxRunS: 120 } });
    expect(ok.ok).toBe(true);
    expect(fw.config()).toMatchObject({ refillStartPct: 15, refillStopPct: 80, refillMaxRunS: 120 });
    const bad = await fw.cmd({ command: 'set_config', patch: { refillStartPct: 60, refillStopPct: 65 } });
    expect(bad).toMatchObject({ ok: false, error: 'invalid_refill_thresholds' });
    expect(describeError(bad.error)).toMatch(/10 pontos/);
    await fw.cmd({ command: 'get_config' });
    expect(fw.config()).toMatchObject({ refillStartPct: 15, refillStopPct: 80 });
  });

  it('seguidor solar: encontra o sol, vai ao ângulo manual e volta ao automático', async () => {
    await fw.cmd({ command: 'get_status' });
    expect(fw.telemetry()).toMatchObject({ sunAngle: 90, trackerAuto: true });

    await fw.ctl('#set sun=120 light=60');
    await fw.ctl('#tick 60000');
    await fw.cmd({ command: 'get_status' });
    expect(Math.abs((fw.telemetry().sunAngle ?? 0) - 120)).toBeLessThanOrEqual(6);
    expect(fw.telemetry().sunState).toBe('aligned');
    expect(fw.telemetry().sunLight).toBeGreaterThan(30);

    expect((await fw.cmd({ command: 'set_tracker', angle: 45 })).ok).toBe(true);
    await fw.ctl('#tick 20000');
    await fw.cmd({ command: 'get_status' });
    expect(fw.telemetry()).toMatchObject({ sunAngle: 45, trackerAuto: false, sunState: 'manual' });
    expect(fw.config().trackerAuto).toBe(false);

    expect((await fw.cmd({ command: 'set_tracker', mode: 'auto' })).ok).toBe(true);
    await fw.ctl('#tick 60000');
    await fw.cmd({ command: 'get_status' });
    expect(Math.abs((fw.telemetry().sunAngle ?? 0) - 120)).toBeLessThanOrEqual(6);
    expect(fw.telemetry().trackerAuto).toBe(true);
  });

  it('seguidor solar: no escuro o servo fica parado e o app vê "dark"', async () => {
    await fw.ctl('#set sun=130 light=60');
    await fw.ctl('#tick 60000');
    await fw.cmd({ command: 'get_status' });
    const parado = fw.telemetry().sunAngle;
    await fw.ctl('#set light=1');
    await fw.ctl('#tick 120000');
    await fw.cmd({ command: 'get_status' });
    expect(fw.telemetry().sunState).toBe('dark');
    expect(Math.abs((fw.telemetry().sunAngle ?? 0) - (parado ?? 0))).toBeLessThanOrEqual(2);
  });

  it('seguidor solar: comando inválido volta como erro (ângulo fora de 0–180, auto + ângulo)', async () => {
    expect(await fw.cmd({ command: 'set_tracker', angle: 400 })).toMatchObject({ ok: false, error: 'invalid_value' });
    expect(await fw.cmd({ command: 'set_tracker', mode: 'auto', angle: 30 })).toMatchObject({ ok: false, error: 'invalid_value' });
    expect(await fw.cmd({ command: 'set_tracker' })).toMatchObject({ ok: false, error: 'invalid_value' });
  });

  it('set_config do seguidor: curso e tolerância validados', async () => {
    expect((await fw.cmd({ command: 'set_config', patch: { trackerMinDeg: 30, trackerMaxDeg: 150, trackerDeadbandPct: 5, trackerInvert: true } })).ok).toBe(true);
    expect(fw.config()).toMatchObject({ trackerMinDeg: 30, trackerMaxDeg: 150, trackerDeadbandPct: 5, trackerInvert: true });
    expect(await fw.cmd({ command: 'set_config', patch: { trackerMinDeg: 100, trackerMaxDeg: 105 } }))
      .toMatchObject({ ok: false, error: 'invalid_tracker_range' });
  });
});
