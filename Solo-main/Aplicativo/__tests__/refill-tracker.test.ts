// Reabastecimento com água da chuva (bomba 2) e seguidor solar: protocolo, notificações e textos.
import {
  evaluate, EngineState, INITIAL_ENGINE_STATE, MSG_RAIN_EMPTY, MSG_WATER_EMPTY,
} from '../src/notifications/engine';
import { buildCommandLine, parseMessage } from '../src/protocol/codec';
import { describeError, describeRefillBlock, describeRefillFault, describeSunState, formatSun, refillButton } from '../src/protocol/texts';
import { Command, LOCAL_ONLY_COMMANDS, Telemetry } from '../src/protocol/types';

const NEW_TELEMETRY =
  '{"type":"telemetry","seq":42,"uptime_s":1234,"soil_humidity":65,"soil_raw":2023,"temperature":24,"air_humidity":68,' +
  '"water_level":75,"water_distance_cm":8.5,"pump_status":false,"pump_manual":false,"pump_remaining_s":0,"cooldown_remaining_s":0,' +
  '"automatic_mode":true,"connection_status":true,"pump_block":"none","fault":"none","refill_status":true,"refill_manual":false,' +
  '"refill_remaining_s":240,"refill_auto":true,"rain_water":true,"refill_block":"none","refill_fault":"none","sun_angle":117,' +
  '"sun_light":62,"sun_left":58,"sun_right":65,"tracker_auto":true,"sun_state":"tracking"}';

// Firmware ANTIGO (antes do reabastecimento e do seguidor): o app não pode quebrar com ele.
const OLD_TELEMETRY =
  '{"type":"telemetry","seq":42,"uptime_s":1234,"soil_humidity":65,"soil_raw":2023,"temperature":24,"air_humidity":68,' +
  '"water_level":75,"water_distance_cm":8.5,"pump_status":false,"pump_manual":false,"pump_remaining_s":0,"cooldown_remaining_s":0,' +
  '"automatic_mode":true,"connection_status":true,"pump_block":"none","fault":"none"}';

const OLD_CONFIG =
  '{"type":"config","soil_dry_pct":35,"soil_target_pct":60,"water_low_pct":25,"water_block_pct":10,"max_run_s":30,"manual_run_s":15,' +
  '"cooldown_s":600,"soil_raw_dry":3200,"soil_raw_wet":1400,"tank_empty_cm":20,"tank_full_cm":4,"automatic_mode":true}';

const tel = (o: Record<string, unknown> = {}): Telemetry => {
  const m = parseMessage(JSON.stringify({ ...JSON.parse(NEW_TELEMETRY), ...o }));
  if (!m || m.type !== 'telemetry') throw new Error('telemetria inválida no teste');
  return m;
};

describe('telemetria com reabastecimento e seguidor solar', () => {
  it('lê os campos novos', () => {
    expect(parseMessage(NEW_TELEMETRY)).toMatchObject({
      refillOn: true, refillManual: false, refillRemainingS: 240, refillAuto: true, rainWater: true,
      refillBlock: 'none', refillFault: 'none',
      sunAngle: 117, sunLight: 62, sunLeft: 58, sunRight: 65, trackerAuto: true, sunState: 'tracking',
      // os campos antigos continuam iguais
      soilHumidity: 65, waterLevel: 75, pumpOn: false,
    });
  });
  it('firmware antigo: campos novos ficam "desconhecidos" (null), nunca inventados', () => {
    expect(parseMessage(OLD_TELEMETRY)).toMatchObject({
      rainWater: null, sunAngle: null, sunLight: null, refillOn: false, refillBlock: 'none', refillFault: 'none',
      trackerAuto: true, sunState: 'manual',
    });
  });
  it('sem leitura dos LDR a luz vem null, mas o ângulo do servo continua conhecido', () => {
    const t = tel({ sun_light: null, sun_left: null, sun_right: null });
    expect(t).toMatchObject({ sunLight: null, sunLeft: null, sunRight: null, sunAngle: 117 });
  });
  it('valores desconhecidos nos enums viram o padrão seguro', () => {
    expect(tel({ refill_block: 'xyz', refill_fault: 'xyz', sun_state: 'xyz' }))
      .toMatchObject({ refillBlock: 'none', refillFault: 'none', sunState: 'manual' });
  });
  it('lê a config nova e usa os padrões do firmware quando ele é antigo', () => {
    const novo = parseMessage(
      OLD_CONFIG.replace('"automatic_mode":true}',
        '"automatic_mode":true,"refill_start_pct":15,"refill_stop_pct":85,"refill_max_run_s":120,"refill_auto":false,' +
        '"tracker_auto":false,"tracker_min_deg":10,"tracker_max_deg":170,"tracker_deadband_pct":5,"tracker_invert":true}'),
    );
    expect(novo).toMatchObject({
      type: 'config', refillStartPct: 15, refillStopPct: 85, refillMaxRunS: 120, refillAuto: false,
      trackerAuto: false, trackerMinDeg: 10, trackerMaxDeg: 170, trackerDeadbandPct: 5, trackerInvert: true,
    });
    expect(parseMessage(OLD_CONFIG)).toMatchObject({
      type: 'config', refillStartPct: 20, refillStopPct: 90, refillMaxRunS: 300, refillAuto: true,
      trackerAuto: true, trackerMinDeg: 20, trackerMaxDeg: 160, trackerDeadbandPct: 4, trackerInvert: false,
    });
  });
  it('lê os eventos do reabastecimento', () => {
    expect(parseMessage('{"type":"event","event":"refill_started","manual":true}'))
      .toEqual({ type: 'event', event: 'refill_started', manual: true, reason: undefined });
    expect(parseMessage('{"type":"event","event":"refill_stopped","manual":false,"reason":"rain_empty"}'))
      .toEqual({ type: 'event', event: 'refill_stopped', manual: false, reason: 'rain_empty' });
    expect(parseMessage('{"type":"event","event":"refill_boom","manual":false}')).toBeNull();
  });
});

describe('comandos do reabastecimento e do seguidor', () => {
  const j = (c: Command, id = 1) => JSON.parse(buildCommandLine(c, id));

  it('refill_on / refill_off / set_refill_mode', () => {
    expect(j({ command: 'refill_on' })).toEqual({ id: 1, command: 'refill_on' });
    expect(j({ command: 'refill_on', duration_s: 90 })).toEqual({ id: 1, command: 'refill_on', duration_s: 90 });
    expect(j({ command: 'refill_off' }, 2)).toEqual({ id: 2, command: 'refill_off' });
    expect(j({ command: 'set_refill_mode', mode: 'manual' }, 3)).toEqual({ id: 3, command: 'set_refill_mode', mode: 'manual' });
  });
  it('set_tracker: modo e/ou ângulo (inteiro)', () => {
    expect(j({ command: 'set_tracker', mode: 'auto' })).toEqual({ id: 1, command: 'set_tracker', mode: 'auto' });
    expect(j({ command: 'set_tracker', angle: 44.6 })).toEqual({ id: 1, command: 'set_tracker', angle: 45 });
    expect(j({ command: 'set_tracker', mode: 'manual', angle: 30 })).toEqual({ id: 1, command: 'set_tracker', mode: 'manual', angle: 30 });
  });
  it('set_config converte as chaves novas para snake_case, inclusive o booleano', () => {
    expect(j({ command: 'set_config', patch: { refillStartPct: 15, refillStopPct: 85, refillMaxRunS: 120 } }))
      .toEqual({ id: 1, command: 'set_config', refill_start_pct: 15, refill_stop_pct: 85, refill_max_run_s: 120 });
    expect(j({ command: 'set_config', patch: { trackerMinDeg: 10, trackerMaxDeg: 170, trackerDeadbandPct: 5, trackerInvert: true } }))
      .toEqual({ id: 1, command: 'set_config', tracker_min_deg: 10, tracker_max_deg: 170, tracker_deadband_pct: 5, tracker_invert: true });
    expect(j({ command: 'set_config', patch: { trackerInvert: false } })).toEqual({ id: 1, command: 'set_config', tracker_invert: false });
  });
  it('cada comando cabe nos 320 bytes que o firmware aceita por linha', () => {
    const biggest: Command[] = [
      { command: 'set_config', patch: { refillStartPct: 100, refillStopPct: 100, refillMaxRunS: 65535 } },
      { command: 'set_config', patch: { trackerMinDeg: 180, trackerMaxDeg: 180, trackerDeadbandPct: 100, trackerInvert: false } },
      { command: 'set_tracker', mode: 'manual', angle: 180 },
      { command: 'refill_on', duration_s: 65535 },
    ];
    for (const c of biggest) expect(buildCommandLine(c, 2147483000).length).toBeLessThan(320);
  });
  it('refill/seguidor funcionam também pela internet (não são comandos "só locais")', () => {
    for (const c of ['refill_on', 'refill_off', 'set_refill_mode', 'set_tracker'] as const)
      expect(LOCAL_ONLY_COMMANDS).not.toContain(c);
    expect(LOCAL_ONLY_COMMANDS).toContain('set_config');
  });
});

// ---------------------------------------------------------------------------------------- notificações
const cfg = { soilDryPct: 35, waterLowPct: 25, waterBlockPct: 10 };
function run(seq: Partial<Record<string, unknown>>[], start: EngineState = INITIAL_ENGINE_STATE) {
  let st = start;
  const all: { level: string; kind: string; message: string }[] = [];
  seq.forEach((p, i) => {
    const r = evaluate(st, tel(p), cfg, 1000 + i);
    st = r.state;
    r.notifications.forEach((n) => all.push({ level: n.level, kind: n.kind, message: n.message }));
  });
  return { all, st };
}
type Got = { level: string; kind: string; message: string };
const of = (kind: string, r: { all: Got[] }) => r.all.filter((n) => n.kind === kind);
const water = (r: { all: Got[] }) => r.all.filter((n) => n.kind !== 'soil_ok' && n.kind !== 'soil_dry');

describe('reservatório vazio => ALERTA para reabastecer', () => {
  it('avisa quando chega ao nível de bloqueio da bomba', () => {
    const r = run([{ water_level: 8 }]);
    expect(of('water_empty', r)).toEqual([{ level: 'ALERTA', kind: 'water_empty', message: MSG_WATER_EMPTY }]);
    expect(MSG_WATER_EMPTY).toMatch(/vazio/);
  });
  it('só uma vez enquanto continuar vazio, e de novo se esvaziar outra vez', () => {
    expect(of('water_empty', run(Array(30).fill({ water_level: 5 })))).toHaveLength(1);
    expect(of('water_empty', run([{ water_level: 5 }, { water_level: 90 }, { water_level: 5 }]))).toHaveLength(2);
  });
  it('histerese: oscilar perto do limite não repete o aviso', () => {
    const r = run([10, 11, 9, 12, 8, 14].map((w) => ({ water_level: w })));
    expect(of('water_empty', r)).toHaveLength(1);
    expect(run([{ water_level: 9 }, { water_level: 15 }, { water_level: 10 }]).all.filter((n) => n.kind === 'water_empty')).toHaveLength(2);
  });
  it('pouca água (25 %) continua sendo ATENÇÃO; vazio (<= 10 %) soma o ALERTA', () => {
    const r = run([{ water_level: 20 }, { water_level: 8 }]);
    expect(water(r).map((n) => `${n.level}:${n.kind}`)).toEqual(['ATENÇÃO:water_low', 'ALERTA:water_empty']);
  });
  it('sem leitura do sensor não alerta; sem waterBlockPct na config (firmware antigo) também não', () => {
    expect(run([{ water_level: null }]).all.filter((n) => n.kind === 'water_empty')).toHaveLength(0);
    const r = evaluate(INITIAL_ENGINE_STATE, tel({ water_level: 3 }), { soilDryPct: 35, waterLowPct: 25 }, 1);
    expect(r.notifications.some((n) => n.kind === 'water_empty')).toBe(false);
  });
  it('estado salvo por uma versão antiga do app (sem os campos novos) continua válido', () => {
    const legacy = { soil: 'ok', water: 'ok', fault: 'none' } as EngineState;
    const r = run([{ water_level: 5 }], legacy);
    expect(of('water_empty', r)).toHaveLength(1);
  });
});

describe('reservatório baixo e SEM água da chuva', () => {
  it('avisa uma vez e só de novo se a situação se repetir', () => {
    const r = run([
      { water_level: 15, rain_water: false }, { water_level: 15, rain_water: false },
      { water_level: 15, rain_water: true },
      { water_level: 15, rain_water: false },
    ]);
    expect(of('rain_empty', r).map((n) => n.level)).toEqual(['ATENÇÃO', 'ATENÇÃO']);
    expect(MSG_RAIN_EMPTY).toMatch(/chuva/);
  });
  it('reservatório OK e caixa da chuva vazia não é problema', () => {
    expect(of('rain_empty', run([{ water_level: 80, rain_water: false }]))).toHaveLength(0);
  });
  it('firmware antigo (rain_water ausente) nunca gera esse aviso', () => {
    const old = parseMessage(OLD_TELEMETRY) as Telemetry;
    const r = evaluate(INITIAL_ENGINE_STATE, { ...old, waterLevel: 5 }, cfg, 1);
    expect(r.notifications.some((n) => n.kind === 'rain_empty')).toBe(false);
  });
});

describe('falha do reabastecimento', () => {
  it('notifica ao surgir, não repete e notifica de novo se reaparecer', () => {
    const r = run([
      { refill_fault: 'refill_ineffective' }, { refill_fault: 'refill_ineffective' },
      { refill_fault: 'none' }, { refill_fault: 'refill_driver' },
    ]);
    const f = of('refill_fault', r);
    expect(f).toHaveLength(2);
    expect(f[0].message).toMatch(/não subiu/);
    expect(f[1].message).toMatch(/relé/);
  });
});

// ---------------------------------------------------------------------------------------- textos e botão
describe('textos', () => {
  it('erros novos do firmware têm texto em português (não aparece o código cru)', () => {
    for (const code of [
      'rain_empty', 'already_full', 'refill_fault', 'invalid_refill_thresholds', 'invalid_refill_run',
      'invalid_tracker_range', 'invalid_tracker_deadband',
    ]) expect(describeError(code)).not.toMatch(/^Erro: /);
  });
  it('bloqueios e falhas do reabastecimento', () => {
    expect(describeRefillBlock('rain_empty')).toMatch(/caixa da chuva/);
    expect(describeRefillBlock('reservoir_full')).toBeNull();
    expect(describeRefillBlock('none')).toBeNull();
    expect(describeRefillFault('refill_ineffective')).toMatch(/mangueira/);
    expect(describeRefillFault('none')).toBeNull();
  });
  it('cada situação do seguidor tem descrição', () => {
    for (const s of ['manual', 'tracking', 'aligned', 'dark', 'saturated', 'sensor_fault', 'limit'] as const)
      expect(describeSunState(s).length).toBeGreaterThan(3);
  });
  it('formatSun: ângulo e luz relativa; "--" sem dados', () => {
    expect(formatSun(tel())).toBe('117° · luz 62%');
    expect(formatSun(tel({ sun_light: null }))).toBe('117° · luz --%');
    expect(formatSun(null)).toBe('--');
    expect(formatSun(parseMessage(OLD_TELEMETRY) as Telemetry)).toBe('--');
  });
});

describe('botão "Reabastecer"', () => {
  it('escondido sem dados ou com firmware antigo', () => {
    expect(refillButton(null, false, false).hidden).toBe(true);
    expect(refillButton(parseMessage(OLD_TELEMETRY) as Telemetry, true, false).hidden).toBe(true);
  });
  it('pronto para ligar quando não há bloqueio', () => {
    expect(refillButton(tel({ refill_status: false }), true, false))
      .toMatchObject({ hidden: false, disabled: false, running: false, label: 'Reabastecer com água da chuva' });
  });
  it('vira "Parar" enquanto a bomba 2 está ligada', () => {
    expect(refillButton(tel({ refill_status: true }), true, false))
      .toMatchObject({ running: true, disabled: false, label: 'Parar reabastecimento' });
  });
  it('desabilitado, com o motivo no texto, em cada bloqueio', () => {
    const lbl = (b: string) => refillButton(tel({ refill_status: false, refill_block: b }), true, false);
    expect(lbl('rain_empty')).toMatchObject({ disabled: true, label: 'Sem água na caixa da chuva' });
    expect(lbl('reservoir_full')).toMatchObject({ disabled: true, label: 'Reservatório cheio' });
    expect(lbl('reservoir_sensor').disabled).toBe(true);
    expect(lbl('refill_fault').disabled).toBe(true);
  });
  it('sem conexão ao vivo ou ocupado não deixa tocar', () => {
    expect(refillButton(tel({ refill_status: false }), false, false).disabled).toBe(true);
    expect(refillButton(tel({ refill_status: false }), true, true).disabled).toBe(true);
    expect(refillButton(tel({ refill_status: true }), false, false).disabled).toBe(true);
  });
});
