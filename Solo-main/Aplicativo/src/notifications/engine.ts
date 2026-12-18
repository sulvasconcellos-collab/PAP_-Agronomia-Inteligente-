import { DeviceConfig, Telemetry } from '../protocol/types';

export type Level = 'ALERTA' | 'INFORMAÇÃO' | 'ATENÇÃO';
export type Kind = 'soil_dry' | 'soil_ok' | 'water_low' | 'water_empty' | 'rain_empty' | 'fault' | 'refill_fault';

export interface AppNotification {
  id: string;
  level: Level;
  kind: Kind;
  message: string;
  timestamp: number;
}

export interface EngineState {
  soil: 'unknown' | 'dry' | 'ok';
  water: 'unknown' | 'low' | 'ok';
  fault: string;
  empty?: 'unknown' | 'yes' | 'no';
  rain?: 'unknown' | 'starved' | 'ok';
  refillFault?: string;
}

export const INITIAL_ENGINE_STATE: EngineState = {
  soil: 'unknown', water: 'unknown', fault: 'none', empty: 'unknown', rain: 'unknown', refillFault: 'none',
};

// Textos definidos na especificação do projeto.
export const MSG_SOIL_DRY = 'A terra está seca! É necessário irrigar.';
export const MSG_SOIL_OK = 'A humidade da plantação está adequada.';
export const MSG_WATER_LOW = 'O reservatório está com pouca água.';
export const MSG_WATER_EMPTY = 'O reservatório está vazio! Reabasteça a caixa de água.';
export const MSG_RAIN_EMPTY = 'O reservatório está baixo e não há água de chuva na caixa para reabastecer.';

// Histerese: evita notificações repetidas quando a leitura oscila em torno do limite.
export const SOIL_HYSTERESIS = 3;
export const WATER_HYSTERESIS = 5;

const FAULT_TEXT: Record<string, string> = {
  irrigation_ineffective: 'Falha detectada: a irrigação automática foi travada porque a umidade não aumentou após 3 ciclos.',
  pump_driver: 'Falha detectada: o relé da bomba não respondeu ao comando.',
};
const REFILL_FAULT_TEXT: Record<string, string> = {
  refill_ineffective: 'Falha no reabastecimento: o nível do reservatório não subiu após 2 ciclos. Verifique mangueira e bomba da chuva.',
  refill_driver: 'Falha detectada: o relé da bomba de reabastecimento não respondeu ao comando.',
};

export interface EvaluateResult {
  state: EngineState;
  notifications: AppNotification[];
}

export function evaluate(
  prev: EngineState,
  t: Telemetry,
  cfg: Pick<DeviceConfig, 'soilDryPct' | 'waterLowPct'> & Partial<Pick<DeviceConfig, 'waterBlockPct'>>,
  now: number,
): EvaluateResult {
  const state: EngineState = { ...prev };
  const out: AppNotification[] = [];
  const push = (level: Level, kind: Kind, message: string) =>
    out.push({ id: `${now}-${kind}-${out.length}`, level, kind, message, timestamp: now });

  // --- solo (ignora leitura nula: sensor com falha não gera "seca" nem "adequada")
  if (t.soilHumidity !== null) {
    const h = t.soilHumidity;
    let next: EngineState['soil'];
    if (prev.soil === 'dry') next = h >= cfg.soilDryPct + SOIL_HYSTERESIS ? 'ok' : 'dry';
    else next = h < cfg.soilDryPct ? 'dry' : 'ok';
    if (next !== prev.soil) {
      state.soil = next;
      if (next === 'dry') push('ALERTA', 'soil_dry', MSG_SOIL_DRY);
      else push('INFORMAÇÃO', 'soil_ok', MSG_SOIL_OK);
    }
  }

  // --- reservatório
  if (t.waterLevel !== null) {
    const w = t.waterLevel;
    let next: EngineState['water'];
    if (prev.water === 'low') next = w >= cfg.waterLowPct + WATER_HYSTERESIS ? 'ok' : 'low';
    else next = w < cfg.waterLowPct ? 'low' : 'ok';
    if (next !== prev.water) {
      state.water = next;
      if (next === 'low') push('ATENÇÃO', 'water_low', MSG_WATER_LOW);
    }

    // Vazio: no nível em que o firmware bloqueia a bomba de irrigação (waterBlockPct), com histerese.
    if (cfg.waterBlockPct !== undefined) {
      const was = prev.empty ?? 'unknown';
      let e: 'yes' | 'no';
      if (was === 'yes') e = w >= cfg.waterBlockPct + WATER_HYSTERESIS ? 'no' : 'yes';
      else e = w <= cfg.waterBlockPct ? 'yes' : 'no';
      if (e !== was) {
        state.empty = e;
        if (e === 'yes') push('ALERTA', 'water_empty', MSG_WATER_EMPTY);
      }
    }
  }

  // --- reservatório baixo e SEM água de chuva (boia da caixa da chuva): ninguém vai reabastecer sozinho
  if (t.rainWater !== null && t.waterLevel !== null) {
    const starved = state.water === 'low' && t.rainWater === false;
    const was = prev.rain ?? 'unknown';
    const next: 'starved' | 'ok' = starved ? 'starved' : 'ok';
    if (next !== was) {
      state.rain = next;
      if (next === 'starved') push('ATENÇÃO', 'rain_empty', MSG_RAIN_EMPTY);
    }
  }

  // --- falhas latched do firmware (extra: falha silenciosa da irrigação seria perigosa)
  if (t.fault !== prev.fault) {
    state.fault = t.fault;
    if (t.fault !== 'none') push('ATENÇÃO', 'fault', FAULT_TEXT[t.fault] ?? `Falha detectada: ${t.fault}`);
  }

  // --- falha do reabastecimento (bomba 2)
  const rf = t.refillFault;
  if (rf !== (prev.refillFault ?? 'none')) {
    state.refillFault = rf;
    if (rf !== 'none') push('ATENÇÃO', 'refill_fault', REFILL_FAULT_TEXT[rf] ?? `Falha detectada: ${rf}`);
  }

  return { state, notifications: out };
}
