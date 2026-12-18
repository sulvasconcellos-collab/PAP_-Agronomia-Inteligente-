import Paho from 'paho-mqtt';
import { Transport } from '../protocol/session';

export interface MqttSettings {
  host: string;
  port: number;
  path: string;
  tls: boolean;
  user: string;
  pass: string;
  deviceId: string;
}

export type MqttState = 'idle' | 'connecting' | 'connected' | 'reconnecting';
export type Presence = 'unknown' | 'online' | 'offline';

export const MQTT_TOPIC_ROOT = 'domotica';
const BACKOFF_MS = [1000, 2000, 4000, 8000, 15000, 30000];
const DEVICE_ID_RE = /^[0-9a-f]{16}$/;

export const DEFAULT_MQTT_SETTINGS: MqttSettings = {
  host: '', port: 8884, path: '/mqtt', tls: true, user: '', pass: '', deviceId: '',
};

export function validateMqttSettings(s: MqttSettings): string | null {
  if (!/^[A-Za-z0-9]([A-Za-z0-9.-]{0,62}[A-Za-z0-9])?$/.test(s.host)) return 'Endereço do broker inválido.';
  if (!Number.isInteger(s.port) || s.port < 1 || s.port > 65535) return 'Porta do broker inválida.';
  if (!s.path.startsWith('/')) return 'O caminho do WebSocket deve começar com "/" (ex.: /mqtt).';
  if (!DEVICE_ID_RE.test(s.deviceId)) return 'O ID do dispositivo deve ter 16 caracteres hexadecimais (a-f, 0-9).';
  return null;
}

export function topicsFor(deviceId: string) {
  const base = `${MQTT_TOPIC_ROOT}/${deviceId}`;
  return { base, cmd: `${base}/cmd`, telemetry: `${base}/telemetry`, resp: `${base}/resp`, status: `${base}/status` };
}

export class MqttTransport implements Transport {
  private client: Paho.Client | null = null;
  private settings: MqttSettings | null = null;
  private wanted = false;
  private state: MqttState = 'idle';
  private presence: Presence = 'unknown';
  private attempt = 0;
  private retryTimer: ReturnType<typeof setTimeout> | null = null;
  private topics: ReturnType<typeof topicsFor> | null = null;
  private lastError: string | null = null;

  private stateListeners = new Set<(s: MqttState) => void>();
  private presenceListeners = new Set<(p: Presence) => void>();
  private dataListeners = new Set<(text: string) => void>();
  private connectedListeners = new Set<() => void>();
  private disconnectedListeners = new Set<() => void>();

  onState(cb: (s: MqttState) => void) { this.stateListeners.add(cb); return () => this.stateListeners.delete(cb); }
  onPresence(cb: (p: Presence) => void) { this.presenceListeners.add(cb); return () => this.presenceListeners.delete(cb); }
  onData(cb: (text: string) => void) { this.dataListeners.add(cb); return () => this.dataListeners.delete(cb); }
  onConnected(cb: () => void) { this.connectedListeners.add(cb); return () => this.connectedListeners.delete(cb); }
  onDisconnected(cb: () => void) { this.disconnectedListeners.add(cb); return () => this.disconnectedListeners.delete(cb); }
  getState(): MqttState { return this.state; }
  getPresence(): Presence { return this.presence; }
  getLastError(): string | null { return this.lastError; }

  private setState(s: MqttState) {
    if (s === this.state) return;
    this.state = s;
    this.stateListeners.forEach((l) => l(s));
  }
  private setPresence(p: Presence) {
    if (p === this.presence) return;
    this.presence = p;
    this.presenceListeners.forEach((l) => l(p));
  }

  connect(settings: MqttSettings): string | null {
    const err = validateMqttSettings(settings);
    if (err) { this.lastError = err; return err; }
    this.closeClient();
    this.settings = { ...settings, host: settings.host.trim() };
    this.topics = topicsFor(settings.deviceId);
    this.wanted = true;
    this.attempt = 0;
    this.lastError = null;
    this.open();
    return null;
  }

  disconnect(): void {
    this.wanted = false;
    if (this.retryTimer) { clearTimeout(this.retryTimer); this.retryTimer = null; }
    const was = this.state === 'connected';
    this.closeClient();
    this.setPresence('unknown');
    this.setState('idle');
    if (was) this.disconnectedListeners.forEach((l) => l());
  }

  private closeClient() {
    const c = this.client;
    this.client = null;
    if (c) {
      try { c.onConnectionLost = () => {}; if (c.isConnected()) c.disconnect(); } catch {}
    }
  }

  private open() {
    const s = this.settings;
    const topics = this.topics;
    if (!s || !topics || !this.wanted) return;
    this.setState(this.attempt === 0 ? 'connecting' : 'reconnecting');

    const clientId = `domotica-app-${Math.random().toString(16).slice(2, 10)}`;
    const client = new Paho.Client(s.host, s.port, s.path, clientId);
    this.client = client;

    client.onConnectionLost = (resp) => {
      if (this.client !== client) return;
      this.client = null;
      this.lastError = resp?.errorMessage || null;
      this.setPresence('unknown');
      this.disconnectedListeners.forEach((l) => l());
      this.failed();
    };
    client.onMessageArrived = (m) => {
      if (this.client !== client) return;
      let payload = '';
      try { payload = m.payloadString; } catch { return; }
      if (m.destinationName === topics.status) {
        this.setPresence(payload === 'online' ? 'online' : payload === 'offline' ? 'offline' : 'unknown');
      } else if (m.destinationName === topics.telemetry || m.destinationName === topics.resp) {
        const text = payload.endsWith('\n') ? payload : payload + '\n';
        this.dataListeners.forEach((l) => l(text));
      }
    };

    client.connect({
      useSSL: s.tls,
      userName: s.user || undefined,
      password: s.user ? s.pass || undefined : undefined,
      keepAliveInterval: 30,
      cleanSession: true,
      timeout: 10,
      onSuccess: () => {
        if (this.client !== client) { try { client.disconnect(); } catch {} return; }
        try {
          client.subscribe(topics.status, { qos: 0 });
          client.subscribe(topics.telemetry, { qos: 0 });
          client.subscribe(topics.resp, { qos: 0 });
        } catch (e) {
          this.lastError = e instanceof Error ? e.message : 'subscribe_failed';
          this.closeClient();
          this.failed();
          return;
        }
        this.attempt = 0;
        this.lastError = null;
        this.setState('connected');
        this.connectedListeners.forEach((l) => l());
      },
      onFailure: (e) => {
        if (this.client !== client) return;
        this.client = null;
        this.lastError = e?.errorMessage || 'connect_failed';
        this.failed();
      },
    });
  }

  private failed() {
    if (!this.wanted) { this.setState('idle'); return; }
    this.setState('reconnecting');
    const delay = BACKOFF_MS[Math.min(this.attempt, BACKOFF_MS.length - 1)];
    this.attempt++;
    if (this.retryTimer) clearTimeout(this.retryTimer);
    this.retryTimer = setTimeout(() => { this.retryTimer = null; this.open(); }, delay);
  }

  async write(text: string): Promise<void> {
    const c = this.client;
    if (!c || this.state !== 'connected' || !this.topics || !c.isConnected()) throw new Error('not_connected');
    c.send(this.topics.cmd, text.replace(/[\r\n]+$/, ''), 0, false);
  }
}
