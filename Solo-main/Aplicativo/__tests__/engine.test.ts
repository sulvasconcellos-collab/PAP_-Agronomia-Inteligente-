import {
  evaluate, EngineState, INITIAL_ENGINE_STATE,
  MSG_SOIL_DRY, MSG_SOIL_OK, MSG_WATER_LOW,
} from '../src/notifications/engine';
import { Telemetry } from '../src/protocol/types';

const cfg = { soilDryPct: 35, waterLowPct: 25 };

const tel = (p: Partial<Telemetry> = {}): Telemetry => ({
  type: 'telemetry', seq: 1, uptimeS: 10, soilHumidity: 50, soilRaw: 2000, temperature: 24, airHumidity: 60,
  waterLevel: 80, waterDistanceCm: 7, pumpOn: false, pumpManual: false, pumpRemainingS: 0, cooldownRemainingS: 0,
  automaticMode: true, connectionStatus: true, pumpBlock: 'none', fault: 'none',
  refillOn: false, refillManual: false, refillRemainingS: 0, refillAuto: true, rainWater: true,
  refillBlock: 'none', refillFault: 'none',
  sunAngle: 90, sunLight: 60, sunLeft: 55, sunRight: 55, trackerAuto: true, sunState: 'aligned', ...p,
});

function run(seq: Partial<Telemetry>[], start: EngineState = INITIAL_ENGINE_STATE) {
  let st = start;
  const all: { level: string; message: string }[] = [];
  seq.forEach((p, i) => {
    const r = evaluate(st, tel(p), cfg, 1000 + i);
    st = r.state;
    r.notifications.forEach((n) => all.push({ level: n.level, message: n.message }));
  });
  return { all, st };
}

describe('textos e classificações da especificação', () => {
  it('terra seca => ALERTA', () => {
    expect(run([{ soilHumidity: 20 }]).all).toEqual([{ level: 'ALERTA', message: 'A terra está seca! É necessário irrigar.' }]);
    expect(MSG_SOIL_DRY).toBe('A terra está seca! É necessário irrigar.');
  });
  it('umidade adequada => INFORMAÇÃO', () => {
    expect(run([{ soilHumidity: 55 }]).all).toEqual([{ level: 'INFORMAÇÃO', message: 'A humidade da plantação está adequada.' }]);
    expect(MSG_SOIL_OK).toBe('A humidade da plantação está adequada.');
  });
  it('pouca água => ATENÇÃO', () => {
    expect(run([{ waterLevel: 10 }]).all.filter((n) => n.level === 'ATENÇÃO'))
      .toEqual([{ level: 'ATENÇÃO', message: 'O reservatório está com pouca água.' }]);
    expect(MSG_WATER_LOW).toBe('O reservatório está com pouca água.');
  });
});

describe('sem repetição a cada leitura', () => {
  it('50 leituras iguais geram apenas 1 notificação de solo', () => {
    const { all } = run(Array(50).fill({ soilHumidity: 20 }));
    expect(all).toHaveLength(1);
  });
  it('reservatório baixo contínuo notifica uma vez', () => {
    const { all } = run(Array(30).fill({ waterLevel: 5 }));
    expect(all.filter((n) => n.level === 'ATENÇÃO')).toHaveLength(1);
  });
  it('não repete após reiniciar o app com o estado persistido', () => {
    const first = run([{ soilHumidity: 20, waterLevel: 10 }]);
    const again = run([{ soilHumidity: 20, waterLevel: 10 }], first.st);
    expect(again.all).toHaveLength(0);
  });
});

describe('muda de estado => nova notificação', () => {
  it('seca -> adequada -> seca', () => {
    const { all } = run([{ soilHumidity: 20 }, { soilHumidity: 70 }, { soilHumidity: 20 }]);
    expect(all.map((n) => n.level)).toEqual(['ALERTA', 'INFORMAÇÃO', 'ALERTA']);
  });
  it('reservatório baixo -> reabastecido -> baixo de novo', () => {
    const { all } = run([{ waterLevel: 10 }, { waterLevel: 90 }, { waterLevel: 10 }]);
    expect(all.filter((n) => n.level === 'ATENÇÃO')).toHaveLength(2);
  });
});

describe('histerese (leitura oscilando no limite)', () => {
  it('solo oscilando 34/36/34/36 não gera enxurrada', () => {
    const { all } = run([34, 36, 34, 36, 34, 36].map((h) => ({ soilHumidity: h })));
    expect(all.map((n) => n.level)).toEqual(['ALERTA']);
  });
  it('solo só volta a "adequado" ao passar do limite + histerese', () => {
    const { all } = run([{ soilHumidity: 30 }, { soilHumidity: 37 }, { soilHumidity: 38 }]);
    expect(all.map((n) => n.level)).toEqual(['ALERTA', 'INFORMAÇÃO']);
  });
  it('reservatório oscilando em torno de 25% não repete aviso', () => {
    const { all } = run([24, 26, 24, 27, 23].map((w) => ({ waterLevel: w })));
    expect(all.filter((n) => n.level === 'ATENÇÃO')).toHaveLength(1);
  });
});

describe('sensores com falha (null) não geram alertas falsos', () => {
  it('solo null não notifica e não altera o estado', () => {
    const r = run([{ soilHumidity: 60 }, { soilHumidity: null }, { soilHumidity: null }]);
    expect(r.all).toHaveLength(1);
    expect(r.st.soil).toBe('ok');
  });
  it('reservatório null não notifica "pouca água"', () => {
    expect(run([{ waterLevel: null, soilHumidity: null }]).all).toHaveLength(0);
  });
});

describe('falhas do firmware', () => {
  it('notifica uma vez ao surgir e de novo se reaparecer', () => {
    const { all } = run([{ fault: 'irrigation_ineffective' }, { fault: 'irrigation_ineffective' }, { fault: 'none' }, { fault: 'pump_driver' }]);
    const f = all.filter((n) => n.message.startsWith('Falha detectada'));
    expect(f).toHaveLength(2);
  });
});

describe('usa os limites configurados no ESP32', () => {
  it('limite de solo seco diferente muda a decisão', () => {
    const r1 = evaluate(INITIAL_ENGINE_STATE, tel({ soilHumidity: 45 }), { soilDryPct: 50, waterLowPct: 25 }, 1);
    expect(r1.notifications[0].level).toBe('ALERTA');
    const r2 = evaluate(INITIAL_ENGINE_STATE, tel({ soilHumidity: 45 }), { soilDryPct: 30, waterLowPct: 25 }, 1);
    expect(r2.notifications[0].level).toBe('INFORMAÇÃO');
  });
});
