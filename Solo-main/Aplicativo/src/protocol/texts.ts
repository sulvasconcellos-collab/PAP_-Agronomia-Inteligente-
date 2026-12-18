// Textos em português para códigos vindos do firmware.
import { FaultCode, PumpBlock, RefillBlock, RefillFault, SunState, Telemetry } from './types';

const ERRORS: Record<string, string> = {
  reservoir_empty: 'Reservatório vazio ou com nível insuficiente. Reabasteça antes de irrigar.',
  reservoir_sensor_fault: 'Sensor do reservatório sem leitura válida. Por segurança a bomba não liga.',
  pump_fault: 'Há uma falha ativa na bomba. Verifique e use "Limpar falha".',
  too_soon: 'Aguarde alguns segundos antes de acionar a bomba novamente.',
  rain_empty: 'Não há água na caixa da chuva (boia). A bomba de reabastecimento não liga a seco.',
  already_full: 'O reservatório já está no nível de parada do reabastecimento.',
  refill_fault: 'Há uma falha ativa no reabastecimento. Verifique mangueira e bomba e use "Limpar falha".',
  invalid_refill_thresholds: 'O nível para ligar o reabastecimento precisa ser menor que o de parar (com pelo menos 10 pontos de diferença).',
  invalid_refill_run: 'Tempo máximo do reabastecimento inválido.',
  invalid_tracker_range: 'O ângulo mínimo do servo precisa ser menor que o máximo (diferença de pelo menos 10°, até 180°).',
  invalid_tracker_deadband: 'A tolerância do seguidor solar precisa ficar entre 1 e 50 %.',
  invalid_mode: 'Modo inválido.',
  invalid_value: 'Valor fora da faixa permitida.',
  invalid_soil_thresholds: 'O limite de "solo seco" precisa ser menor que o de "umidade alvo".',
  invalid_water_thresholds: 'O limite de bloqueio precisa ser menor que o de "pouca água".',
  invalid_max_run: 'Tempo máximo de irrigação inválido.',
  invalid_manual_run: 'O tempo da rega manual não pode passar do tempo máximo.',
  soil_calibration_too_close: 'Os valores seco e úmido ficaram muito próximos. Confira o sensor e refaça.',
  soil_calibration_out_of_range: 'Valor de calibração fora do intervalo do sensor.',
  tank_calibration_invalid: 'Distâncias do reservatório inválidas (vazio deve ser maior que cheio).',
  sensor_unavailable: 'O sensor está sem leitura válida no momento.',
  invalid_target: 'Alvo de calibração inválido.',
  invalid_json: 'Comando não entendido pelo ESP32.',
  unknown_command: 'Comando desconhecido pelo firmware (versão incompatível?).',
  local_only: 'Por segurança, isso só pode ser feito por Bluetooth, perto do ESP32 (não pela internet).',
  wifi_ssid_required: 'Informe o nome da rede Wi-Fi (SSID).',
  wifi_password_too_short: 'A senha do Wi-Fi precisa ter de 8 a 63 caracteres (ou ficar vazia em rede aberta).',
  invalid_mqtt_host: 'Endereço do broker MQTT inválido (use só letras, números, ponto e hífen).',
  invalid_mqtt_port: 'Porta do broker MQTT inválida.',
  invalid_device_id: 'Identificador do dispositivo inválido.',
  ble_required: 'Conecte-se ao ESP32 por Bluetooth para fazer isso.',
  timeout: 'O ESP32 não respondeu a tempo.',
  not_connected: 'Sem conexão com o ESP32.',
};

export function describeError(code: string | undefined): string {
  if (!code) return 'Erro desconhecido.';
  return ERRORS[code] ?? `Erro: ${code}`;
}

export function describeBlock(b: PumpBlock): string | null {
  switch (b) {
    case 'reservoir_empty': return 'Bomba bloqueada: reservatório vazio.';
    case 'reservoir_sensor': return 'Bomba bloqueada: sensor do reservatório sem leitura.';
    case 'pump_fault': return 'Bomba bloqueada por falha.';
    default: return null;
  }
}

export function describeRefillBlock(b: RefillBlock): string | null {
  switch (b) {
    case 'rain_empty': return 'Sem água na caixa da chuva: o reabastecimento está parado.';
    case 'reservoir_sensor': return 'Reabastecimento parado: sensor do reservatório sem leitura.';
    case 'refill_fault': return 'Reabastecimento bloqueado por falha.';
    default: return null;
  }
}

export function describeRefillFault(f: RefillFault): string | null {
  switch (f) {
    case 'refill_ineffective':
      return 'O reabastecimento foi travado: 2 ciclos seguidos não elevaram o nível. Verifique mangueira, bomba e a tomada de água da caixa da chuva.';
    case 'refill_driver':
      return 'O relé da bomba de reabastecimento acusou falha. Verifique a ligação.';
    default:
      return null;
  }
}

export interface RefillButton { label: string; disabled: boolean; running: boolean; hidden: boolean }
export function refillButton(t: Telemetry | null, live: boolean, busy: boolean): RefillButton {
  // Firmware sem o recurso (não envia a boia) ou sem dados: não mostra o botão.
  if (!t || t.rainWater === null) return { label: 'Reabastecer', disabled: true, running: false, hidden: true };
  if (t.refillOn) return { label: 'Parar reabastecimento', disabled: !live || busy, running: true, hidden: false };
  const base = { running: false, hidden: false };
  if (!live) return { ...base, label: 'Reabastecer com água da chuva', disabled: true };
  switch (t.refillBlock) {
    case 'refill_fault': return { ...base, label: 'Reabastecimento com falha', disabled: true };
    case 'reservoir_sensor': return { ...base, label: 'Reabastecer (sensor sem leitura)', disabled: true };
    case 'reservoir_full': return { ...base, label: 'Reservatório cheio', disabled: true };
    case 'rain_empty': return { ...base, label: 'Sem água na caixa da chuva', disabled: true };
    default: return { ...base, label: 'Reabastecer com água da chuva', disabled: busy };
  }
}

export function describeSunState(s: SunState): string {
  switch (s) {
    case 'manual': return 'ângulo escolhido por você';
    case 'tracking': return 'seguindo o sol';
    case 'aligned': return 'alinhado com o sol';
    case 'dark': return 'pouca luz (parado)';
    case 'saturated': return 'luz forte demais para os LDR (reduza o resistor fixo)';
    case 'sensor_fault': return 'sem leitura dos LDR (parado)';
    case 'limit': return 'sol fora do curso do servo (no limite)';
    default: return '';
  }
}

export function describeFault(f: FaultCode): string | null {
  switch (f) {
    case 'irrigation_ineffective':
      return 'A irrigação automática foi travada: 3 ciclos seguidos não aumentaram a umidade. Verifique mangueira, bomba e sensor.';
    case 'pump_driver':
      return 'O driver do relé acusou falha. Verifique a ligação do relé.';
    default:
      return null;
  }
}

const STOP: Record<string, string> = {
  user: 'parada pelo usuário',
  target_reached: 'umidade alvo atingida',
  timeout: 'tempo máximo do ciclo',
  reservoir_empty: 'reservatório vazio',
  reservoir_sensor_fault: 'falha no sensor do reservatório',
  soil_sensor_fault: 'falha no sensor de solo',
  client_disconnected: 'aplicativo desconectou',
  pump_fault: 'falha na bomba',
  // reabastecimento (bomba 2)
  full: 'reservatório cheio',
  rain_empty: 'acabou a água da chuva',
  refill_fault: 'falha no reabastecimento',
};
export function describeStopReason(r: string | undefined): string {
  return (r && STOP[r]) || r || '';
}

export function formatSun(t: Telemetry | null): string {
  if (!t || t.sunAngle === null) return '--';
  const light = t.sunLight === null ? '--' : `${Math.round(t.sunLight)}`;
  return `${Math.round(t.sunAngle)}° · luz ${light}%`;
}
