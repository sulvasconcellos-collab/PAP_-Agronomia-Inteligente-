// Ajustes (acesso discreto pela engrenagem): conexão (Bluetooth / Wi-Fi / MQTT), calibração e limites.
import { MaterialCommunityIcons } from '@expo/vector-icons';
import React, { useEffect, useState } from 'react';
import { Alert, Pressable, ScrollView, StyleSheet, Switch, Text, TextInput, View } from 'react-native';
import { ConnectionMode } from '../../link/LinkManager';
import { describeRefillFault, describeSunState } from '../../protocol/texts';
import { CalibrationTarget, ConfigPatch, DeviceConfig } from '../../protocol/types';
import { RemoteForm, useDevice } from '../../state/DeviceProvider';
import { Button } from '../components/Button';
import { colors, font, radius, space } from '../theme';
import { formatValue } from './Dashboard';

// ---------------------------------------------------------------------------------- componentes
function Field(props: {
  label: string; value: string; onChange: (v: string) => void; placeholder?: string; secure?: boolean;
  keyboard?: 'default' | 'numeric' | 'url'; hint?: string;
}) {
  return (
    <View style={{ gap: 4 }}>
      <Text style={styles.label}>{props.label}</Text>
      <TextInput
        accessibilityLabel={props.label}
        style={styles.input}
        value={props.value}
        onChangeText={props.onChange}
        placeholder={props.placeholder}
        placeholderTextColor={colors.muted}
        secureTextEntry={props.secure}
        autoCapitalize="none"
        autoCorrect={false}
        keyboardType={props.keyboard === 'numeric' ? 'number-pad' : props.keyboard === 'url' ? 'url' : 'default'}
      />
      {props.hint ? <Text style={styles.hint}>{props.hint}</Text> : null}
    </View>
  );
}

function Stepper(props: { label: string; hint?: string; value: number; min: number; max: number; step: number; unit: string; onChange: (v: number) => void }) {
  const { label, hint, value, min, max, step, unit, onChange } = props;
  return (
    <View style={styles.stepRow}>
      <View style={{ flex: 1 }}>
        <Text style={styles.stepLabel}>{label}</Text>
        {hint ? <Text style={styles.hint}>{hint}</Text> : null}
      </View>
      <Pressable accessibilityRole="button" accessibilityLabel={`Diminuir ${label}`} onPress={() => onChange(Math.max(min, value - step))} style={styles.stepBtn}>
        <MaterialCommunityIcons name="minus" size={22} color={colors.text} />
      </Pressable>
      <Text style={styles.stepVal}>{value}{unit}</Text>
      <Pressable accessibilityRole="button" accessibilityLabel={`Aumentar ${label}`} onPress={() => onChange(Math.min(max, value + step))} style={styles.stepBtn}>
        <MaterialCommunityIcons name="plus" size={22} color={colors.text} />
      </Pressable>
    </View>
  );
}

function Segmented<T extends string>(props: { value: T; options: { key: T; label: string }[]; onChange: (v: T) => void }) {
  return (
    <View style={styles.seg}>
      {props.options.map((o) => {
        const on = o.key === props.value;
        return (
          <Pressable key={o.key} accessibilityRole="button" accessibilityState={{ selected: on }} onPress={() => props.onChange(o.key)} style={[styles.segItem, on && styles.segOn]}>
            <Text style={[styles.segTxt, on && { color: colors.onLeaf }]}>{o.label}</Text>
          </Pressable>
        );
      })}
    </View>
  );
}

const yesNo = (b: boolean, yes: string, no: string) => (b ? yes : no);

// ---------------------------------------------------------------------------------- rascunho dos limites
interface Draft { soilDryPct: number; soilTargetPct: number; waterLowPct: number; waterBlockPct: number; manualRunS: number; maxRunS: number; cooldownMin: number }
const toDraft = (c: DeviceConfig): Draft => ({
  soilDryPct: c.soilDryPct, soilTargetPct: c.soilTargetPct, waterLowPct: c.waterLowPct, waterBlockPct: c.waterBlockPct,
  manualRunS: c.manualRunS, maxRunS: c.maxRunS, cooldownMin: Math.round(c.cooldownS / 60),
});

interface RefillDraft { start: number; stop: number; maxRunS: number }
const toRefillDraft = (c: DeviceConfig): RefillDraft => ({ start: c.refillStartPct, stop: c.refillStopPct, maxRunS: c.refillMaxRunS });
interface TrackerDraft { min: number; max: number; deadband: number; invert: boolean }
const toTrackerDraft = (c: DeviceConfig): TrackerDraft => ({ min: c.trackerMinDeg, max: c.trackerMaxDeg, deadband: c.trackerDeadbandPct, invert: c.trackerInvert });

export function Settings({ onOpenScan, onOpenAlerts }: { onOpenScan: () => void; onOpenAlerts: () => void }) {
  const d = useDevice();
  const cfg = d.config;
  const t = d.telemetry;
  const bleUp = d.link === 'connected';

  // ----- limites
  const [draft, setDraft] = useState<Draft | null>(cfg ? toDraft(cfg) : null);
  const [dirty, setDirty] = useState(false);
  useEffect(() => { if (cfg && !dirty) setDraft(toDraft(cfg)); }, [cfg, dirty]);
  const set = (k: keyof Draft) => (v: number) => { setDraft((p) => (p ? { ...p, [k]: v } : p)); setDirty(true); };
  const saveLimits = async () => {
    if (!draft) return;
    const patch: ConfigPatch = {
      soilDryPct: draft.soilDryPct, soilTargetPct: draft.soilTargetPct, waterLowPct: draft.waterLowPct,
      waterBlockPct: draft.waterBlockPct, manualRunS: draft.manualRunS, maxRunS: draft.maxRunS, cooldownS: draft.cooldownMin * 60,
    };
    if (await d.saveConfig(patch)) setDirty(false);
  };

  // ----- reabastecimento (bomba 2) e seguidor solar: cada grupo tem seu rascunho e seu comando
  const [rDraft, setRDraft] = useState<RefillDraft | null>(cfg ? toRefillDraft(cfg) : null);
  const [rDirty, setRDirty] = useState(false);
  useEffect(() => { if (cfg && !rDirty) setRDraft(toRefillDraft(cfg)); }, [cfg, rDirty]);
  const setR = (k: keyof RefillDraft) => (v: number) => { setRDraft((p) => (p ? { ...p, [k]: v } : p)); setRDirty(true); };
  const saveRefill = async () => {
    if (!rDraft) return;
    if (await d.saveConfig({ refillStartPct: rDraft.start, refillStopPct: rDraft.stop, refillMaxRunS: rDraft.maxRunS })) setRDirty(false);
  };

  const [tDraft, setTDraft] = useState<TrackerDraft | null>(cfg ? toTrackerDraft(cfg) : null);
  const [tDirty, setTDirty] = useState(false);
  useEffect(() => { if (cfg && !tDirty) setTDraft(toTrackerDraft(cfg)); }, [cfg, tDirty]);
  const setT = <K extends keyof TrackerDraft>(k: K) => (v: TrackerDraft[K]) => { setTDraft((p) => (p ? { ...p, [k]: v } : p)); setTDirty(true); };
  const saveTracker = async () => {
    if (!tDraft) return;
    const patch: ConfigPatch = { trackerMinDeg: tDraft.min, trackerMaxDeg: tDraft.max, trackerDeadbandPct: tDraft.deadband, trackerInvert: tDraft.invert };
    if (await d.saveConfig(patch)) setTDirty(false);
  };
  // Ângulo manual: mostra o valor tocado na hora e volta a seguir a telemetria depois de alguns segundos.
  const [manualAngle, setManualAngle] = useState<number | null>(null);
  useEffect(() => {
    if (manualAngle === null) return;
    const id = setTimeout(() => setManualAngle(null), 4000);
    return () => clearTimeout(id);
  }, [manualAngle]);
  const sunAngle = manualAngle ?? t?.sunAngle ?? null;
  const moveServo = (deg: number) => {
    const lo = cfg?.trackerMinDeg ?? 0, hi = cfg?.trackerMaxDeg ?? 180;
    const v = Math.max(lo, Math.min(hi, deg));
    setManualAngle(v);
    void d.setTrackerAngle(v);
  };

  // ----- Wi-Fi / MQTT
  const r = d.remote;
  const ms = d.mqttSettings;
  const [form, setForm] = useState<RemoteForm & { deviceId: string }>({
    enabled: false, wifiSsid: '', wifiPassword: '', mqttHost: '', espPort: 8883, mqttTls: true,
    mqttUser: '', mqttPassword: '', wsPort: 8884, wsPath: '/mqtt', deviceId: '',
  });
  const [formDirty, setFormDirty] = useState(false);
  useEffect(() => {
    if (formDirty) return;
    setForm((f) => ({
      ...f,
      enabled: r?.enabled ?? f.enabled,
      wifiSsid: r?.wifiSsid ?? f.wifiSsid,
      mqttHost: r?.mqttHost || ms.host || f.mqttHost,
      espPort: r?.mqttPort ?? f.espPort,
      mqttTls: r ? r.mqttTls : ms.tls,
      mqttUser: r?.mqttUser || ms.user || f.mqttUser,
      wsPort: ms.port, wsPath: ms.path, deviceId: r?.deviceId || ms.deviceId || f.deviceId,
    }));
  }, [r, ms, formDirty]);
  const upd = <K extends keyof typeof form>(k: K) => (v: (typeof form)[K]) => { setForm((p) => ({ ...p, [k]: v })); setFormDirty(true); };
  const num = (s: string) => { const n = parseInt(s.replace(/\D/g, ''), 10); return Number.isFinite(n) ? n : 0; };

  const sendToEsp = async () => {
    if (await d.provisionRemote(form)) { setFormDirty(false); }
  };
  const saveInApp = async () => {
    const ok = await d.saveMqtt({
      host: form.mqttHost.trim(), port: form.wsPort, path: form.wsPath.trim() || '/mqtt', tls: form.mqttTls,
      user: form.mqttUser, pass: form.mqttPassword || ms.pass, deviceId: form.deviceId.trim().toLowerCase(),
    });
    if (ok) setFormDirty(false);
  };

  // ----- calibração
  const capture = (target: CalibrationTarget, what: string, current: number | null | undefined, unit: string) => {
    if (current === null || current === undefined) { Alert.alert('Sem leitura', 'O sensor não está enviando uma leitura válida agora.'); return; }
    Alert.alert('Gravar calibração', `Gravar a leitura atual (${current}${unit}) como "${what}"?`, [
      { text: 'Cancelar', style: 'cancel' },
      { text: 'Gravar', onPress: () => void d.calibrate(target) },
    ]);
  };
  const calibEnabled = bleUp && d.live && !!cfg;

  const modeOptions: { key: ConnectionMode; label: string }[] = [
    { key: 'auto', label: 'Automático' }, { key: 'ble', label: 'Bluetooth' }, { key: 'mqtt', label: 'Wi-Fi/MQTT' },
  ];

  return (
    <ScrollView contentContainerStyle={styles.content} showsVerticalScrollIndicator={false} keyboardShouldPersistTaps="handled">
      <View style={styles.card}>
        <Text style={styles.h2}>Conexão com o ESP32</Text>
        <Segmented value={d.mode} options={modeOptions} onChange={(m) => void d.setMode(m)} />
        <Text style={styles.hint}>
          Automático usa o Bluetooth quando estiver perto e passa para Wi-Fi/MQTT (internet, inclusive 4G/5G) quando não estiver.
          A irrigação automática roda no próprio ESP32: não depende do app, do Wi-Fi nem do MQTT.
        </Text>
        <Text style={styles.body}>
          Em uso agora: {d.activeChannel === 'ble' ? 'Bluetooth' : d.activeChannel === 'mqtt' ? 'Wi-Fi/MQTT' : 'nenhum'}
          {d.live ? ' (recebendo dados)' : ''}
        </Text>
      </View>

      <View style={styles.card}>
        <Text style={styles.h2}>Bluetooth</Text>
        <Text style={styles.body}>
          {d.deviceName ? `${d.deviceName} — ${bleUp ? 'conectado' : d.link === 'bluetooth_off' ? 'Bluetooth do celular desligado' : d.link === 'unauthorized' ? 'sem permissão' : 'desconectado'}` : 'Nenhum ESP32 pareado'}
        </Text>
        <View style={{ flexDirection: 'row', gap: space.sm }}>
          <View style={{ flex: 1 }}><Button small title={d.deviceName ? 'Trocar' : 'Conectar a Domotica-ESP32'} onPress={onOpenScan} /></View>
          {d.deviceName && <View style={{ flex: 1 }}><Button small variant="ghost" title="Esquecer" onPress={() => void d.disconnect()} /></View>}
        </View>
      </View>

      <View style={styles.card}>
        <Text style={styles.h2}>Wi-Fi e MQTT</Text>
        <View style={styles.statusBox}>
          <Text style={styles.body}>ESP32 — Wi-Fi: {r ? yesNo(r.wifiConnected, `conectado${r.ip ? ` (${r.ip}` : ''}${r.wifiRssi !== null ? `, ${r.wifiRssi} dBm` : ''}${r.ip ? ')' : ''}`, r.enabled ? 'procurando rede…' : 'desativado') : 'conecte por Bluetooth para ver'}</Text>
          <Text style={styles.body}>ESP32 — MQTT: {r ? yesNo(r.mqttConnected, 'conectado ao broker', r.enabled ? 'offline' : 'desativado') : '—'}</Text>
          <Text style={styles.body}>
            Aplicativo — MQTT: {d.mqttState === 'connected' ? `conectado (ESP32 ${d.presence === 'online' ? 'online' : d.presence === 'offline' ? 'offline' : 'sem status'})` : d.mqttState === 'idle' ? 'inativo' : 'conectando…'}
          </Text>
          {d.mqttError ? <Text style={[styles.hint, { color: colors.amber }]}>{d.mqttError}</Text> : null}
        </View>

        <View style={styles.switchRow}>
          <Text style={styles.body}>Ativar Wi-Fi/MQTT no ESP32</Text>
          <Switch value={form.enabled} onValueChange={upd('enabled')} trackColor={{ true: colors.leafDeep, false: colors.surfaceHi }} thumbColor="#fff" />
        </View>

        <Field label="Wi-Fi (SSID)" value={form.wifiSsid} onChange={upd('wifiSsid')} placeholder="Nome da rede 2,4 GHz" />
        <Field label="Senha do Wi-Fi" value={form.wifiPassword} onChange={upd('wifiPassword')} secure
          placeholder={r?.hasWifiPassword ? '•••••••• (manter)' : 'Vazio = rede aberta'} />
        <Text style={styles.hint}>O ESP32 só conecta em redes de 2,4 GHz.</Text>

        <Field label="Broker MQTT (endereço)" value={form.mqttHost} onChange={upd('mqttHost')} placeholder="xxxx.s1.eu.hivemq.cloud" keyboard="url" />
        <View style={{ flexDirection: 'row', gap: space.sm }}>
          <View style={{ flex: 1 }}><Field label="Porta ESP32 (TLS)" value={String(form.espPort)} onChange={(v) => upd('espPort')(num(v))} keyboard="numeric" hint="HiveMQ: 8883" /></View>
          <View style={{ flex: 1 }}><Field label="Porta app (WS)" value={String(form.wsPort)} onChange={(v) => upd('wsPort')(num(v))} keyboard="numeric" hint="HiveMQ: 8884" /></View>
        </View>
        <Field label="Caminho WebSocket" value={form.wsPath} onChange={upd('wsPath')} placeholder="/mqtt" />
        <View style={styles.switchRow}>
          <Text style={styles.body}>Usar TLS (criptografia)</Text>
          <Switch value={form.mqttTls} onValueChange={upd('mqttTls')} trackColor={{ true: colors.leafDeep, false: colors.surfaceHi }} thumbColor="#fff" />
        </View>
        <Field label="Usuário MQTT" value={form.mqttUser} onChange={upd('mqttUser')} />
        <Field label="Senha MQTT" value={form.mqttPassword} onChange={upd('mqttPassword')} secure
          placeholder={r?.hasMqttPassword || ms.pass ? '•••••••• (manter)' : ''} />
        <Field label="ID do dispositivo" value={form.deviceId} onChange={upd('deviceId')} placeholder="16 caracteres (preenchido via Bluetooth)"
          hint="O ESP32 gera esse ID no primeiro boot (aparece no Monitor Serial). Ao conectar por Bluetooth o app o preenche sozinho." />

        <Button title="Enviar ao ESP32 (via Bluetooth)" onPress={() => void sendToEsp()} disabled={!bleUp} loading={d.busy} />
        <Button variant="ghost" title="Salvar só no aplicativo" onPress={() => void saveInApp()} />
        {!bleUp && <Text style={styles.hint}>Para enviar Wi-Fi/MQTT ao ESP32 é preciso estar conectado por Bluetooth. Por segurança, o ESP32 recusa credenciais vindas pela internet.</Text>}
      </View>

      <View style={styles.card}>
        <Text style={styles.h2}>Irrigação</Text>
        <View style={styles.switchRow}>
          <View style={{ flex: 1 }}>
            <Text style={styles.body}>Irrigação automática</Text>
            <Text style={styles.hint}>Liga a bomba sozinha quando o solo estiver seco.</Text>
          </View>
          <Switch value={!!t?.automaticMode} disabled={!d.live || !t} onValueChange={(v) => void d.setAutomatic(v)}
            trackColor={{ true: colors.leafDeep, false: colors.surfaceHi }} thumbColor="#fff" />
        </View>
        {t && t.fault !== 'none' && <Button small variant="danger" title="Limpar falha da bomba (exige Bluetooth)" onPress={() => void d.resetFaults()} disabled={!bleUp} />}
        {draft ? (
          <>
            <Stepper label="Solo seco abaixo de" hint="No modo automático, liga a bomba" value={draft.soilDryPct} min={5} max={90} step={1} unit="%" onChange={set('soilDryPct')} />
            <Stepper label="Umidade alvo" hint="Desliga a bomba ao atingir" value={draft.soilTargetPct} min={10} max={100} step={1} unit="%" onChange={set('soilTargetPct')} />
            <Stepper label="Aviso de pouca água" value={draft.waterLowPct} min={5} max={90} step={1} unit="%" onChange={set('waterLowPct')} />
            <Stepper label="Bloquear bomba até" hint="Nível mínimo seguro do reservatório" value={draft.waterBlockPct} min={0} max={80} step={1} unit="%" onChange={set('waterBlockPct')} />
            <Stepper label="Rega manual" value={draft.manualRunS} min={1} max={120} step={1} unit=" s" onChange={set('manualRunS')} />
            <Stepper label="Tempo máximo por ciclo" value={draft.maxRunS} min={1} max={160} step={1} unit=" s" onChange={set('maxRunS')} />
            <Stepper label="Espera entre ciclos automáticos" hint="Tempo para a água chegar ao sensor" value={draft.cooldownMin} min={0} max={180} step={1} unit=" min" onChange={set('cooldownMin')} />
            <Button title="Salvar limites no ESP32" onPress={() => void saveLimits()} disabled={!calibEnabled || !dirty} loading={d.busy} />
            {dirty && <Text style={styles.hint}>O ESP32 confere os valores e recusa combinações inseguras (ex.: bloqueio maior que o aviso).</Text>}
          </>
        ) : (
          <Text style={styles.hint}>Conecte-se ao ESP32 para ver e alterar os limites.</Text>
        )}
        <Text style={styles.hint}>Limites e calibração só podem ser alterados por Bluetooth (o ESP32 recusa esses comandos vindos da internet).</Text>
      </View>

      {(!t || t.rainWater !== null) && (
        <View style={styles.card}>
          <Text style={styles.h2}>Reabastecimento com água da chuva</Text>
          <Text style={styles.hint}>
            A bomba 2 leva a água da caixa da chuva ao reservatório quando o nível cai. Uma boia na caixa da chuva impede a bomba de trabalhar a seco.
          </Text>
          <View style={styles.statusBox}>
            <Text style={styles.body}>Caixa da chuva: {t ? (t.rainWater ? 'com água' : 'SEM água') : '--'}</Text>
            <Text style={styles.body}>Reservatório: {formatValue(t?.waterLevel, '%')}</Text>
            <Text style={styles.body}>
              Bomba 2: {t ? (t.refillOn ? `ligada${t.refillManual ? ' (manual)' : ''} · até ${t.refillRemainingS}s` : 'desligada') : '--'}
            </Text>
          </View>
          <View style={styles.switchRow}>
            <View style={{ flex: 1 }}>
              <Text style={styles.body}>Reabastecimento automático</Text>
              <Text style={styles.hint}>Liga a bomba 2 sozinha quando o reservatório baixar.</Text>
            </View>
            <Switch value={!!t?.refillAuto} disabled={!d.live || !t} onValueChange={(v) => void d.setRefillAuto(v)}
              trackColor={{ true: colors.leafDeep, false: colors.surfaceHi }} thumbColor="#fff" />
          </View>
          {t && t.refillFault !== 'none' && (
            <>
              <Text style={[styles.hint, { color: colors.red }]}>{describeRefillFault(t.refillFault)}</Text>
              <Button small variant="danger" title="Limpar falha do reabastecimento (exige Bluetooth)" onPress={() => void d.resetFaults()} disabled={!bleUp} />
            </>
          )}
          {rDraft ? (
            <>
              <Stepper label="Reabastecer abaixo de" hint="Nível em que a bomba 2 liga (modo automático)" value={rDraft.start} min={1} max={80} step={1} unit="%" onChange={setR('start')} />
              <Stepper label="Parar de reabastecer em" hint="Nível em que a bomba 2 desliga" value={rDraft.stop} min={20} max={100} step={1} unit="%" onChange={setR('stop')} />
              <Stepper label="Tempo máximo por ciclo" hint="Proteção: a bomba para mesmo sem atingir o nível" value={rDraft.maxRunS} min={10} max={600} step={10} unit=" s" onChange={setR('maxRunS')} />
              <Button title="Salvar reabastecimento no ESP32" onPress={() => void saveRefill()} disabled={!calibEnabled || !rDirty} loading={d.busy} />
              {rDirty && <Text style={styles.hint}>O ESP32 exige pelo menos 10 pontos entre "ligar" e "parar" para a bomba não ligar e desligar sem parar.</Text>}
            </>
          ) : (
            <Text style={styles.hint}>Conecte-se ao ESP32 para ver e alterar os limites.</Text>
          )}
        </View>
      )}

      {(!t || t.sunAngle !== null) && (
        <View style={styles.card}>
          <Text style={styles.h2}>Seguidor solar</Text>
          <Text style={styles.hint}>
            Dois LDR (esquerdo e direito) ao lado de uma divisória: o servo gira para o lado mais iluminado até igualá-los.
            Os LDR medem LUZ, não temperatura.
          </Text>
          <View style={styles.statusBox}>
            <Text style={styles.body}>Servo: {sunAngle !== null ? `${Math.round(sunAngle)}°` : '--'}</Text>
            <Text style={styles.body}>
              Luz: {formatValue(t?.sunLight, '%')}  (esquerdo {formatValue(t?.sunLeft, '%')} · direito {formatValue(t?.sunRight, '%')})
            </Text>
            <Text style={styles.body}>Situação: {t ? describeSunState(t.sunState) : '--'}</Text>
            <Text style={styles.body}>Temperatura do ar: {formatValue(t?.temperature, ' °C')}  (DHT22)</Text>
          </View>
          <View style={styles.switchRow}>
            <View style={{ flex: 1 }}>
              <Text style={styles.body}>Seguir o sol automaticamente</Text>
              <Text style={styles.hint}>Desligado: o servo fica no ângulo que você escolher abaixo.</Text>
            </View>
            <Switch value={!!t?.trackerAuto} disabled={!d.live || !t} onValueChange={(v) => void d.setTrackerAuto(v)}
              trackColor={{ true: colors.leafDeep, false: colors.surfaceHi }} thumbColor="#fff" />
          </View>
          {t && !t.trackerAuto && sunAngle !== null && (
            <Stepper label="Ângulo do servo" hint="Toque para mover de 5 em 5 graus" value={Math.round(sunAngle)} min={cfg?.trackerMinDeg ?? 0} max={cfg?.trackerMaxDeg ?? 180} step={5} unit="°"
              onChange={moveServo} />
          )}
          {tDraft ? (
            <>
              <Stepper label="Ângulo mínimo" hint="Fim de curso: protege cabos e estrutura" value={tDraft.min} min={0} max={170} step={5} unit="°" onChange={setT('min')} />
              <Stepper label="Ângulo máximo" value={tDraft.max} min={10} max={180} step={5} unit="°" onChange={setT('max')} />
              <Stepper label="Tolerância" hint="Diferença entre os LDR aceita sem mexer o servo (menor = mais preciso, mais sensível a ruído)" value={tDraft.deadband} min={1} max={20} step={1} unit="%" onChange={setT('deadband')} />
              <View style={styles.switchRow}>
                <View style={{ flex: 1 }}>
                  <Text style={styles.body}>Inverter sentido</Text>
                  <Text style={styles.hint}>Ative se o servo girar para longe do sol.</Text>
                </View>
                <Switch value={tDraft.invert} onValueChange={setT('invert')} trackColor={{ true: colors.leafDeep, false: colors.surfaceHi }} thumbColor="#fff" />
              </View>
              <Button title="Salvar seguidor no ESP32" onPress={() => void saveTracker()} disabled={!calibEnabled || !tDirty} loading={d.busy} />
            </>
          ) : (
            <Text style={styles.hint}>Conecte-se ao ESP32 para ver e alterar o curso do servo.</Text>
          )}
          <Text style={styles.hint}>
            Se a luz aparecer sempre perto de 100 % com sol forte, o divisor do LDR está saturando: use um resistor fixo menor (ex.: 2,2 kΩ → 1 kΩ) ou um difusor sobre os LDR.
            À noite o servo volta ao centro depois de 30 minutos no escuro.
          </Text>
        </View>
      )}

      <View style={styles.card}>
        <Text style={styles.h2}>Calibração do sensor de solo</Text>
        <Text style={styles.hint}>Leitura bruta agora: {t?.soilRaw ?? '--'}   ·   gravado: seco {cfg?.soilRawDry ?? '--'} / molhado {cfg?.soilRawWet ?? '--'}</Text>
        <Text style={styles.hint}>
          1) Sensor de duas hastes seco, no ar (ou solo bem seco): aguarde estabilizar e grave "seco".
          2) Hastes dentro de um copo com água até a marca: grave "molhado". (Sensor capacitivo: mesmo procedimento.)
        </Text>
        <View style={{ flexDirection: 'row', gap: space.sm }}>
          <View style={{ flex: 1 }}><Button small variant="ghost" title="Gravar seco" disabled={!calibEnabled} onPress={() => capture('soil_dry', 'seco', t?.soilRaw, '')} /></View>
          <View style={{ flex: 1 }}><Button small variant="ghost" title="Gravar molhado" disabled={!calibEnabled} onPress={() => capture('soil_wet', 'molhado', t?.soilRaw, '')} /></View>
        </View>
      </View>

      <View style={styles.card}>
        <Text style={styles.h2}>Calibração do reservatório</Text>
        <Text style={styles.hint}>Distância agora: {t?.waterDistanceCm ?? '--'} cm   ·   gravado: vazio {cfg?.tankEmptyCm ?? '--'} / cheio {cfg?.tankFullCm ?? '--'} cm</Text>
        <Text style={styles.hint}>Deixe o reservatório vazio e grave "vazio"; encha até o nível máximo desejado e grave "cheio". O sensor precisa ficar a pelo menos 2 cm da água.</Text>
        <View style={{ flexDirection: 'row', gap: space.sm }}>
          <View style={{ flex: 1 }}><Button small variant="ghost" title="Gravar vazio" disabled={!calibEnabled} onPress={() => capture('tank_empty', 'vazio', t?.waterDistanceCm, ' cm')} /></View>
          <View style={{ flex: 1 }}><Button small variant="ghost" title="Gravar cheio" disabled={!calibEnabled} onPress={() => capture('tank_full', 'cheio', t?.waterDistanceCm, ' cm')} /></View>
        </View>
      </View>

      <View style={styles.card}>
        <Text style={styles.h2}>Notificações</Text>
        <Text style={styles.body}>{d.osNotificationsAllowed ? 'Avisos do sistema ativados.' : 'Avisos do sistema desativados neste aparelho.'}</Text>
        {!d.osNotificationsAllowed && <Button small title="Ativar" onPress={() => void d.requestNotificationPermission()} />}
        <Button small variant="ghost" title="Ver histórico de notificações" onPress={onOpenAlerts} />
        <Text style={styles.hint}>Os avisos são locais: chegam enquanto o app estiver ativo ou mantido em segundo plano pelo sistema.</Text>
      </View>
    </ScrollView>
  );
}

const styles = StyleSheet.create({
  content: { padding: space.lg, paddingBottom: 60, gap: space.md },
  card: { backgroundColor: colors.surface, borderRadius: radius.lg, padding: space.lg, gap: space.md },
  h2: { ...font.h2, color: colors.text },
  body: { ...font.body, color: colors.text },
  hint: { ...font.small, color: colors.muted },
  label: { ...font.small, color: colors.muted, fontWeight: '600' },
  input: { minHeight: 46, borderRadius: radius.sm, borderWidth: 1, borderColor: colors.line, backgroundColor: colors.bg, color: colors.text, paddingHorizontal: 12, fontSize: 16 },
  statusBox: { backgroundColor: colors.bg, borderRadius: radius.sm, padding: space.md, gap: 4 },
  switchRow: { flexDirection: 'row', alignItems: 'center', justifyContent: 'space-between', gap: space.md, minHeight: 44 },
  seg: { flexDirection: 'row', backgroundColor: colors.bg, borderRadius: radius.sm, padding: 3, gap: 3 },
  segItem: { flex: 1, minHeight: 42, alignItems: 'center', justifyContent: 'center', borderRadius: radius.sm - 2 },
  segOn: { backgroundColor: colors.leafDeep },
  segTxt: { ...font.small, color: colors.text, fontWeight: '700' },
  stepRow: { flexDirection: 'row', alignItems: 'center', gap: space.sm },
  stepLabel: { ...font.body, color: colors.text },
  stepBtn: { width: 44, height: 44, borderRadius: radius.sm, backgroundColor: colors.surfaceHi, alignItems: 'center', justifyContent: 'center' },
  stepVal: { ...font.body, fontWeight: '700', color: colors.text, minWidth: 64, textAlign: 'center' },
});
