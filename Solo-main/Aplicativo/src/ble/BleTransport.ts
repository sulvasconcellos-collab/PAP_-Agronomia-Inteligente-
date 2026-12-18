import { PermissionsAndroid, Platform } from 'react-native';
import { BleError, BleManager, Device, State, Subscription } from 'react-native-ble-plx';
import { base64FromText, textFromBase64 } from '../protocol/base64';
import { splitIntoChunks } from '../protocol/codec';
import { Transport } from '../protocol/session';
import { PREFERRED_MTU, RX_CHAR_UUID, SERVICE_UUID, TX_CHAR_UUID } from './uuids';

export type LinkState =
  | 'idle'
  | 'bluetooth_off'
  | 'unauthorized'
  | 'connecting'
  | 'connected'
  | 'reconnecting';

export interface FoundDevice {
  id: string;
  name: string;
  rssi: number | null;
}

const BACKOFF_MS = [1000, 2000, 4000, 8000, 15000];

export class BleTransport implements Transport {
  private manager: BleManager;
  private state: LinkState = 'idle';
  private wantedId: string | null = null;
  private device: Device | null = null;
  private monitorSub: Subscription | null = null;
  private disconnectSub: Subscription | null = null;
  private stateSub: Subscription | null = null;
  private retryTimer: ReturnType<typeof setTimeout> | null = null;
  private attempt = 0;
  private connecting = false;
  private writeChain: Promise<void> = Promise.resolve();

  private stateListeners = new Set<(s: LinkState) => void>();
  private dataListeners = new Set<(text: string) => void>();
  private connectedListeners = new Set<() => void>();
  private disconnectedListeners = new Set<() => void>();

  constructor() {
    this.manager = new BleManager();
    this.stateSub = this.manager.onStateChange((s) => {
      if (s === State.PoweredOff) {
        this.setState('bluetooth_off');
        this.teardownDevice();
      } else if (s === State.Unauthorized) {
        this.setState('unauthorized');
      } else if (s === State.PoweredOn && this.wantedId && this.state !== 'connected') {
        this.scheduleReconnect(0);
      }
    }, true);
  }

  // ---- eventos
  onState(cb: (s: LinkState) => void) { this.stateListeners.add(cb); return () => this.stateListeners.delete(cb); }
  onData(cb: (text: string) => void) { this.dataListeners.add(cb); return () => this.dataListeners.delete(cb); }
  onConnected(cb: () => void) { this.connectedListeners.add(cb); return () => this.connectedListeners.delete(cb); }
  onDisconnected(cb: () => void) { this.disconnectedListeners.add(cb); return () => this.disconnectedListeners.delete(cb); }
  getState(): LinkState { return this.state; }

  private setState(s: LinkState) {
    if (s === this.state) return;
    this.state = s;
    this.stateListeners.forEach((l) => l(s));
  }

  // ---- permissões (Android 12+: SCAN/CONNECT; Android <=11: localização)
  async ensurePermissions(): Promise<boolean> {
    if (Platform.OS !== 'android') return true;
    const api = typeof Platform.Version === 'number' ? Platform.Version : parseInt(String(Platform.Version), 10);
    const wanted =
      api >= 31
        ? [PermissionsAndroid.PERMISSIONS.BLUETOOTH_SCAN, PermissionsAndroid.PERMISSIONS.BLUETOOTH_CONNECT]
        : [PermissionsAndroid.PERMISSIONS.ACCESS_FINE_LOCATION];
    const res = await PermissionsAndroid.requestMultiple(wanted);
    const ok = wanted.every((p) => res[p] === PermissionsAndroid.RESULTS.GRANTED);
    if (!ok) this.setState('unauthorized');
    return ok;
  }

  // ---- varredura
  async startScan(onFound: (d: FoundDevice) => void, onError: (msg: string) => void): Promise<void> {
    if (!(await this.ensurePermissions())) { onError('Permissão de Bluetooth negada.'); return; }
    const st = await this.manager.state();
    if (st !== State.PoweredOn) { onError('Ative o Bluetooth do celular.'); return; }
    await this.manager.startDeviceScan([SERVICE_UUID], { allowDuplicates: false }, (err: BleError | null, dev: Device | null) => {
      if (err) { onError(err.message); return; }
      if (dev) onFound({ id: dev.id, name: dev.localName || dev.name || 'Domotica', rssi: dev.rssi });
    });
  }

  async stopScan(): Promise<void> {
    try { await this.manager.stopDeviceScan(); } catch {}
  }

  // ---- conexão
  async connect(deviceId: string): Promise<void> {
    await this.stopScan();
    this.wantedId = deviceId;
    this.attempt = 0;
    if (!(await this.ensurePermissions())) return;
    this.setState(this.state === 'connected' ? 'connected' : 'connecting');
    this.scheduleReconnect(0);
  }

  async disconnect(): Promise<void> {
    this.wantedId = null;
    if (this.retryTimer) { clearTimeout(this.retryTimer); this.retryTimer = null; }
    const dev = this.device;
    this.teardownDevice();
    if (dev) { try { await this.manager.cancelDeviceConnection(dev.id); } catch {} }
    this.setState('idle');
  }

  private scheduleReconnect(delay: number) {
    if (!this.wantedId) return;
    if (this.retryTimer) clearTimeout(this.retryTimer);
    this.retryTimer = setTimeout(() => { this.retryTimer = null; void this.tryConnect(); }, delay);
  }

  private async tryConnect(): Promise<void> {
    const id = this.wantedId;
    if (!id || this.connecting || this.state === 'connected') return;
    this.connecting = true;
    try {
      const st = await this.manager.state();
      if (st !== State.PoweredOn) { this.setState(st === State.Unauthorized ? 'unauthorized' : 'bluetooth_off'); return; }

      const dev = await this.manager.connectToDevice(id, { requestMTU: PREFERRED_MTU, timeout: 10000 });
      const ready = await dev.discoverAllServicesAndCharacteristics();
      if (this.wantedId !== id) { await this.manager.cancelDeviceConnection(id).catch(() => {}); return; }

      this.device = ready;
      this.disconnectSub = this.manager.onDeviceDisconnected(id, () => this.handleLost());
      this.monitorSub = this.manager.monitorCharacteristicForDevice(id, SERVICE_UUID, TX_CHAR_UUID, (err, ch) => {
        if (err) return;
        if (ch?.value) { const text = textFromBase64(ch.value); this.dataListeners.forEach((l) => l(text)); }
      });
      this.attempt = 0;
      this.setState('connected');
      this.connectedListeners.forEach((l) => l());
    } catch {
      this.teardownDevice();
      if (this.wantedId) {
        this.setState(this.attempt === 0 && this.state === 'connecting' ? 'connecting' : 'reconnecting');
        const delay = BACKOFF_MS[Math.min(this.attempt, BACKOFF_MS.length - 1)];
        this.attempt++;
        this.scheduleReconnect(delay);
      }
    } finally {
      this.connecting = false;
    }
  }

  private handleLost() {
    this.teardownDevice();
    this.disconnectedListeners.forEach((l) => l());
    if (this.wantedId) {
      this.setState('reconnecting');
      this.attempt = 0;
      this.scheduleReconnect(500);
    }
  }

  private teardownDevice() {
    this.monitorSub?.remove(); this.monitorSub = null;
    this.disconnectSub?.remove(); this.disconnectSub = null;
    this.device = null;
  }

  // ---- escrita (fatiada pelo MTU, em ordem, com resposta)
  write(text: string): Promise<void> {
    const job = this.writeChain.then(async () => {
      const dev = this.device;
      if (!dev || this.state !== 'connected') throw new Error('not_connected');
      const mtu = dev.mtu && dev.mtu > 23 ? dev.mtu : 23;
      const size = Math.max(20, Math.min(mtu - 3, 180));
      for (const chunk of splitIntoChunks(text, size)) {
        await this.manager.writeCharacteristicWithResponseForDevice(dev.id, SERVICE_UUID, RX_CHAR_UUID, base64FromText(chunk));
      }
    });
    this.writeChain = job.catch(() => {});
    return job;
  }

  destroy() {
    this.stateSub?.remove();
    void this.disconnect();
    void this.manager.destroy();
  }
}
