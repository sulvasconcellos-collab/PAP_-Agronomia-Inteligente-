import React, { createContext, useCallback, useContext, useEffect, useMemo, useRef, useState } from 'react';
import { BleTransport, FoundDevice, LinkState } from '../ble/BleTransport';
import { Channel, ConnectionMode, LinkManager } from '../link/LinkManager';
import {
  DEFAULT_MQTT_SETTINGS, MqttSettings, MqttState, MqttTransport, Presence, validateMqttSettings,
} from '../mqtt/MqttTransport';
import { AppNotification, evaluate, EngineState, INITIAL_ENGINE_STATE } from '../notifications/engine';
import { permissionGranted, setupNotifications, showSystemNotification } from '../notifications/notifier';
import { DeviceSession } from '../protocol/session';
import { describeError, describeStopReason } from '../protocol/texts';
import {
  CalibrationTarget, Command, ConfigPatch, DeviceConfig, RemoteInfo, RemotePatch, Telemetry,
} from '../protocol/types';
import {
  forgetDevice, HISTORY_LIMIT, loadConnectionMode, loadDevice, loadEngineState, loadHistory,
  loadMqttSettings, saveConnectionMode, saveDevice, saveEngineState, saveHistory, saveMqttSettings,
} from './storage';

export const STALE_AFTER_MS = 8000;

export interface Toast { text: string; kind: 'ok' | 'error' | 'info' }

export interface RemoteForm {
  enabled: boolean;
  wifiSsid: string;
  wifiPassword: string;
  mqttHost: string;
  espPort: number;
  mqttTls: boolean;
  mqttUser: string;
  mqttPassword: string;
  wsPort: number;
  wsPath: string;
}

interface DeviceContextValue {
  // --- Bluetooth
  link: LinkState;
  deviceName: string | null;
  // --- MQTT
  mqttState: MqttState;
  presence: Presence;
  mqttSettings: MqttSettings;
  mqttError: string | null;
  // --- escolha de canal
  mode: ConnectionMode;
  activeChannel: Channel | null;
  dataChannel: Channel | null;

  telemetry: Telemetry | null;
  config: DeviceConfig | null;
  remote: RemoteInfo | null;
  lastUpdate: number | null;
  stale: boolean;
  live: boolean;

  notifications: AppNotification[];
  unread: number;
  osNotificationsAllowed: boolean;

  scanning: boolean;
  found: FoundDevice[];
  scanError: string | null;

  busy: boolean;
  toast: Toast | null;

  startScan(): Promise<void>;
  stopScan(): Promise<void>;
  connectTo(d: FoundDevice): Promise<void>;
  disconnect(): Promise<void>;

  setMode(m: ConnectionMode): Promise<void>;
  saveMqtt(s: MqttSettings): Promise<boolean>;
  refreshRemote(): Promise<void>;
  provisionRemote(f: RemoteForm): Promise<boolean>;

  pumpOn(): Promise<void>;
  pumpOff(): Promise<void>;
  setAutomatic(auto: boolean): Promise<void>;
  refillOn(): Promise<void>;
  refillOff(): Promise<void>;
  setRefillAuto(auto: boolean): Promise<void>;
  setTrackerAuto(auto: boolean): Promise<void>;
  setTrackerAngle(deg: number): Promise<void>;
  saveConfig(patch: ConfigPatch): Promise<boolean>;
  calibrate(target: CalibrationTarget): Promise<boolean>;
  resetFaults(): Promise<void>;
  requestNotificationPermission(): Promise<void>;

  markAllRead(): void;
  clearHistory(): void;
}

const Ctx = createContext<DeviceContextValue | null>(null);

export function useDevice(): DeviceContextValue {
  const v = useContext(Ctx);
  if (!v) throw new Error('useDevice fora do DeviceProvider');
  return v;
}

export function DeviceProvider({ children }: { children: React.ReactNode }) {
  const ble = useMemo(() => new BleTransport(), []);
  const mqtt = useMemo(() => new MqttTransport(), []);
  const bleSession = useMemo(() => new DeviceSession(ble), [ble]);
  const mqttSession = useMemo(() => new DeviceSession(mqtt), [mqtt]);
  const links = useMemo(
    () =>
      new LinkManager({
        ble: { session: bleSession, isUp: () => ble.getState() === 'connected' },
        mqtt: { session: mqttSession, isUp: () => mqtt.getState() === 'connected' && mqtt.getPresence() !== 'offline' },
      }),
    [ble, mqtt, bleSession, mqttSession],
  );

  const [bleState, setBleState] = useState<LinkState>(ble.getState());
  const [mqttState, setMqttState] = useState<MqttState>(mqtt.getState());
  const [presence, setPresence] = useState<Presence>(mqtt.getPresence());
  const [mqttError, setMqttError] = useState<string | null>(null);
  const [mode, setModeState] = useState<ConnectionMode>('auto');
  const [mqttSettings, setMqttSettings] = useState<MqttSettings>(DEFAULT_MQTT_SETTINGS);
  const [deviceName, setDeviceName] = useState<string | null>(null);
  const [telemetry, setTelemetry] = useState<Telemetry | null>(null);
  const [config, setConfig] = useState<DeviceConfig | null>(null);
  const [remote, setRemote] = useState<RemoteInfo | null>(null);
  const [lastUpdate, setLastUpdate] = useState<number | null>(null);
  const [now, setNow] = useState(Date.now());
  const [notifications, setNotifications] = useState<AppNotification[]>([]);
  const [lastSeen, setLastSeen] = useState(Date.now());
  const [osAllowed, setOsAllowed] = useState(false);
  const [scanning, setScanning] = useState(false);
  const [found, setFound] = useState<FoundDevice[]>([]);
  const [scanError, setScanError] = useState<string | null>(null);
  const [busy, setBusy] = useState(false);
  const [toast, setToast] = useState<Toast | null>(null);

  const configRef = useRef<DeviceConfig | null>(null);
  const engineRef = useRef<EngineState>(INITIAL_ENGINE_STATE);
  const historyRef = useRef<AppNotification[]>([]);
  const mqttSettingsRef = useRef<MqttSettings>(DEFAULT_MQTT_SETTINGS);
  const modeRef = useRef<ConnectionMode>('auto');
  const toastTimer = useRef<ReturnType<typeof setTimeout> | null>(null);

  const showToast = useCallback((text: string, kind: Toast['kind'] = 'info') => {
    setToast({ text, kind });
    if (toastTimer.current) clearTimeout(toastTimer.current);
    toastTimer.current = setTimeout(() => setToast(null), 4500);
  }, []);

  const syncMqtt = useCallback((s: MqttSettings, m: ConnectionMode) => {
    if (m === 'ble' || !s.host || !s.deviceId) { mqtt.disconnect(); setMqttError(null); return; }
    const err = mqtt.connect(s);
    setMqttError(err);
  }, [mqtt]);

  // ---- inicialização
  useEffect(() => {
    let cancelled = false;
    (async () => {
      const [hist, eng, dev, savedMode, savedMqtt] = await Promise.all([
        loadHistory(), loadEngineState(), loadDevice(), loadConnectionMode(), loadMqttSettings(),
      ]);
      if (cancelled) return;
      historyRef.current = hist;
      setNotifications(hist);
      engineRef.current = eng;
      modeRef.current = savedMode; links.setMode(savedMode); setModeState(savedMode);
      mqttSettingsRef.current = savedMqtt; setMqttSettings(savedMqtt);
      setOsAllowed(await setupNotifications().catch(() => false));
      if (savedMode !== 'mqtt' && dev) {
        setDeviceName(dev.name);
        void ble.connect(dev.id);
      } else if (dev) {
        setDeviceName(dev.name);
      }
      syncMqtt(savedMqtt, savedMode);
    })();
    return () => { cancelled = true; };
  }, [ble, links, syncMqtt]);

  // relógio para detectar telemetria parada
  useEffect(() => {
    const t = setInterval(() => setNow(Date.now()), 1000);
    return () => clearInterval(t);
  }, []);

  // ---- notificações geradas a partir da telemetria
  const handleTelemetry = useCallback((t: Telemetry) => {
    const cfg = configRef.current;
    if (!cfg) return;
    const res = evaluate(engineRef.current, t, cfg, Date.now());
    if (res.state !== engineRef.current) {
      engineRef.current = res.state;
      void saveEngineState(res.state);
    }
    if (res.notifications.length) {
      historyRef.current = [...res.notifications.slice().reverse(), ...historyRef.current].slice(0, HISTORY_LIMIT);
      setNotifications(historyRef.current);
      void saveHistory(historyRef.current);
      res.notifications.forEach((n) => void showSystemNotification(n));
    }
  }, []);

  // ---- ligações dos transportes / sessões
  useEffect(() => {
    const offs: Array<() => void> = [];

    offs.push(ble.onState(setBleState));
    offs.push(ble.onData((text) => bleSession.feed(text)));
    offs.push(ble.onConnected(() => {
      // Bluetooth conectado: pega config, status e o estado Wi-Fi/MQTT do ESP32.
      bleSession.sendCommand({ command: 'get_config' }).catch(() => {});
      bleSession.sendCommand({ command: 'get_status' }).catch(() => {});
      bleSession.sendCommand({ command: 'get_remote' }).catch(() => {});
    }));
    offs.push(ble.onDisconnected(() => bleSession.reset('not_connected')));

    offs.push(mqtt.onState((s) => { setMqttState(s); if (s === 'connected') setMqttError(null); else setMqttError(mqtt.getLastError()); }));
    offs.push(mqtt.onPresence(setPresence));
    offs.push(mqtt.onData((text) => mqttSession.feed(text)));
    offs.push(mqtt.onConnected(() => {
      mqttSession.sendCommand({ command: 'get_config' }).catch(() => {});
      mqttSession.sendCommand({ command: 'get_status' }).catch(() => {});
    }));
    offs.push(mqtt.onDisconnected(() => mqttSession.reset('not_connected')));

    offs.push(links.onMessage((m) => {
      if (m.type === 'telemetry') {
        setTelemetry(m);
        setLastUpdate(Date.now());
        handleTelemetry(m);
      } else if (m.type === 'config') {
        configRef.current = m;
        setConfig(m);
      } else if (m.type === 'remote') {
        setRemote(m);
        // O ID do dispositivo (tópicos MQTT) vem do ESP32 por Bluetooth: preenche o app sozinho.
        const cur = mqttSettingsRef.current;
        if (m.deviceId && cur.deviceId !== m.deviceId) {
          const next = { ...cur, deviceId: m.deviceId };
          mqttSettingsRef.current = next; setMqttSettings(next);
          void saveMqttSettings(next);
          syncMqtt(next, modeRef.current);
        }
      } else if (m.type === 'event' && m.event === 'pump_stopped' && m.reason && m.reason !== 'user') {
        showToast(`Bomba desligada: ${describeStopReason(m.reason)}.`, 'info');
      } else if (m.type === 'event' && m.event === 'refill_started') {
        showToast(m.manual ? 'Reabastecimento iniciado.' : 'Reabastecimento automático iniciado.', 'info');
      } else if (m.type === 'event' && m.event === 'refill_stopped' && m.reason !== 'user') {
        // "full" é o fim normal; os demais motivos são proteções do firmware e merecem ser vistos
        showToast(
          m.reason === 'full' ? 'Reservatório reabastecido.' : `Reabastecimento parado: ${describeStopReason(m.reason)}.`,
          m.reason === 'full' ? 'ok' : 'info',
        );
      }
    }));

    return () => offs.forEach((o) => o());
  }, [ble, mqtt, bleSession, mqttSession, links, handleTelemetry, showToast, syncMqtt]);

  useEffect(() => () => { links.dispose(); mqtt.disconnect(); ble.destroy(); }, [ble, mqtt, links]);

  // ---- comandos
  const run = useCallback(async (cmd: Command, okText?: string): Promise<boolean> => {
    setBusy(true);
    try {
      const ack = await links.sendCommand(cmd);
      if (!ack.ok) { showToast(describeError(ack.error), 'error'); return false; }
      if (okText) showToast(okText, 'ok');
      return true;
    } catch (e) {
      showToast(describeError(e instanceof Error ? e.message : 'timeout'), 'error');
      return false;
    } finally {
      setBusy(false);
    }
  }, [links, showToast]);

  const refreshRemote = useCallback(async () => { await run({ command: 'get_remote' }); }, [run]);

  const provisionRemote = useCallback(async (f: RemoteForm): Promise<boolean> => {
    // 1) grava e valida o broker no app
    const appSettings: MqttSettings = {
      host: f.mqttHost.trim(), port: f.wsPort, path: f.wsPath.trim() || '/mqtt', tls: f.mqttTls,
      user: f.mqttUser, pass: f.mqttPassword || mqttSettingsRef.current.pass,
      deviceId: remote?.deviceId || mqttSettingsRef.current.deviceId,
    };
    const mqttPatch: RemotePatch = {
      mqttHost: appSettings.host, mqttPort: f.espPort, mqttTls: f.mqttTls, mqttUser: f.mqttUser,
    };
    if (f.mqttPassword) mqttPatch.mqttPassword = f.mqttPassword;
    const wifiPatch: RemotePatch = { enabled: f.enabled, wifiSsid: f.wifiSsid };
    if (f.wifiPassword) wifiPatch.wifiPassword = f.wifiPassword;

    const ok1 = await run({ command: 'set_remote', patch: mqttPatch });
    if (!ok1) return false;
    const ok2 = await run({ command: 'set_remote', patch: wifiPatch }, 'Wi-Fi e MQTT enviados ao ESP32.');
    if (!ok2) return false;

    mqttSettingsRef.current = appSettings; setMqttSettings(appSettings);
    await saveMqttSettings(appSettings);
    syncMqtt(appSettings, modeRef.current);
    void links.sendCommand({ command: 'get_remote' }).catch(() => {});
    return true;
  }, [run, remote, links, syncMqtt]);

  const stale = lastUpdate !== null && !links.live() && (links.active() !== null);
  void now;

  const value: DeviceContextValue = {
    link: bleState, deviceName,
    mqttState, presence, mqttSettings, mqttError,
    mode, activeChannel: links.active(), dataChannel: links.dataChannel(),
    telemetry, config, remote, lastUpdate,
    stale,
    live: links.live(),
    notifications,
    unread: notifications.filter((n) => n.timestamp > lastSeen).length,
    osNotificationsAllowed: osAllowed,
    scanning, found, scanError, busy, toast,

    startScan: async () => {
      setFound([]); setScanError(null); setScanning(true);
      await ble.startScan(
        (d) => setFound((prev) => (prev.some((p) => p.id === d.id) ? prev : [...prev, d])),
        (msg) => { setScanError(msg); setScanning(false); },
      );
      setTimeout(() => { void ble.stopScan(); setScanning(false); }, 15000);
    },
    stopScan: async () => { await ble.stopScan(); setScanning(false); },
    connectTo: async (d) => {
      setScanning(false);
      setDeviceName(d.name);
      await saveDevice({ id: d.id, name: d.name });
      await ble.connect(d.id);
    },
    disconnect: async () => {
      await ble.disconnect();
      await forgetDevice();
      setDeviceName(null); setRemote(null);
    },

    setMode: async (m) => {
      modeRef.current = m; links.setMode(m); setModeState(m);
      await saveConnectionMode(m);
      syncMqtt(mqttSettingsRef.current, m);
    },
    saveMqtt: async (s) => {
      const err = validateMqttSettings(s);
      if (err) { showToast(err, 'error'); return false; }
      mqttSettingsRef.current = s; setMqttSettings(s);
      await saveMqttSettings(s);
      syncMqtt(s, modeRef.current);
      showToast('Broker salvo no aplicativo.', 'ok');
      return true;
    },
    refreshRemote,
    provisionRemote,

    pumpOn: async () => { await run({ command: 'pump_on', mode: 'manual' }, 'Irrigação iniciada.'); },
    pumpOff: async () => { await run({ command: 'pump_off' }, 'Irrigação interrompida.'); },
    setAutomatic: async (auto) => {
      await run({ command: 'set_mode', mode: auto ? 'auto' : 'manual' }, auto ? 'Modo automático ativado.' : 'Modo automático desativado.');
    },
    saveConfig: (patch) => run({ command: 'set_config', patch }, 'Configurações salvas no ESP32.'),
    calibrate: (target) => run({ command: 'calibrate', target }, 'Calibração gravada.'),
    refillOn: async () => { await run({ command: 'refill_on' }, 'Reabastecimento iniciado.'); },
    refillOff: async () => { await run({ command: 'refill_off' }, 'Reabastecimento interrompido.'); },
    setRefillAuto: async (auto) => {
      await run(
        { command: 'set_refill_mode', mode: auto ? 'auto' : 'manual' },
        auto ? 'Reabastecimento automático ativado.' : 'Reabastecimento automático desativado.',
      );
    },
    setTrackerAuto: async (auto) => {
      await run(
        { command: 'set_tracker', mode: auto ? 'auto' : 'manual' },
        auto ? 'O servo vai seguir o sol.' : 'Seguidor solar em modo manual.',
      );
    },
    setTrackerAngle: async (deg) => { await run({ command: 'set_tracker', angle: Math.round(deg) }); },
    resetFaults: async () => { await run({ command: 'reset_faults' }, 'Falhas limpas.'); },
    requestNotificationPermission: async () => {
      setOsAllowed(await setupNotifications().catch(() => false));
      setOsAllowed(await permissionGranted().catch(() => false));
    },

    markAllRead: () => setLastSeen(Date.now()),
    clearHistory: () => { historyRef.current = []; setNotifications([]); void saveHistory([]); },
  };

  return <Ctx.Provider value={value}>{children}</Ctx.Provider>;
}
