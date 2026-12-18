// Persistência local (AsyncStorage): último dispositivo, estado do motor de notificações e histórico.
import AsyncStorage from '@react-native-async-storage/async-storage';
import * as SecureStore from 'expo-secure-store';
import { ConnectionMode } from '../link/LinkManager';
import { DEFAULT_MQTT_SETTINGS, MqttSettings } from '../mqtt/MqttTransport';
import { AppNotification, EngineState, INITIAL_ENGINE_STATE } from '../notifications/engine';

const K_DEVICE = 'domotica.lastDevice';
const K_ENGINE = 'domotica.engineState';
const K_HISTORY = 'domotica.history';
export const HISTORY_LIMIT = 200;

export interface SavedDevice { id: string; name: string }

async function getJson<T>(key: string, fallback: T): Promise<T> {
  try {
    const raw = await AsyncStorage.getItem(key);
    return raw ? (JSON.parse(raw) as T) : fallback;
  } catch {
    return fallback;
  }
}
const setJson = (key: string, v: unknown) => AsyncStorage.setItem(key, JSON.stringify(v)).catch(() => {});

export const loadDevice = () => getJson<SavedDevice | null>(K_DEVICE, null);
export const saveDevice = (d: SavedDevice) => setJson(K_DEVICE, d);
export const forgetDevice = () => AsyncStorage.removeItem(K_DEVICE).catch(() => {});

// Mescla com o estado inicial: estados salvos por versões antigas não têm os campos novos.
export const loadEngineState = async (): Promise<EngineState> => ({
  ...INITIAL_ENGINE_STATE,
  ...(await getJson<Partial<EngineState>>(K_ENGINE, {})),
});
export const saveEngineState = (s: EngineState) => setJson(K_ENGINE, s);

export const loadHistory = () => getJson<AppNotification[]>(K_HISTORY, []);
export const saveHistory = (h: AppNotification[]) => setJson(K_HISTORY, h.slice(0, HISTORY_LIMIT));

// ---- modo de conexão e broker MQTT (a senha do broker fica no armazenamento seguro do sistema)
const K_MODE = 'domotica.connectionMode';
const K_MQTT = 'domotica.mqtt';
const K_MQTT_PASS = 'domotica.mqttPass';

export async function loadConnectionMode(): Promise<ConnectionMode> {
  const v = await getJson<string>(K_MODE, 'auto');
  return v === 'ble' || v === 'mqtt' ? v : 'auto';
}
export const saveConnectionMode = (m: ConnectionMode) => setJson(K_MODE, m);

export async function loadMqttSettings(): Promise<MqttSettings> {
  const base = await getJson<Partial<MqttSettings>>(K_MQTT, {});
  let pass = '';
  try { pass = (await SecureStore.getItemAsync(K_MQTT_PASS)) ?? ''; } catch {}
  return { ...DEFAULT_MQTT_SETTINGS, ...base, pass };
}

export async function saveMqttSettings(s: MqttSettings): Promise<void> {
  const { pass, ...rest } = s;
  await setJson(K_MQTT, rest);
  try {
    if (pass) await SecureStore.setItemAsync(K_MQTT_PASS, pass);
    else await SecureStore.deleteItemAsync(K_MQTT_PASS);
  } catch {}
}
