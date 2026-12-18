import { MaterialCommunityIcons } from '@expo/vector-icons';
import React from 'react';
import { Pressable, ScrollView, StyleSheet, Text, View } from 'react-native';
import { describeBlock, describeFault, describeRefillBlock, describeRefillFault, formatSun, refillButton } from '../../protocol/texts';
import { useDevice } from '../../state/DeviceProvider';
import { colors, font, radius, space } from '../theme';

type IconName = React.ComponentProps<typeof MaterialCommunityIcons>['name'];

export function formatValue(v: number | null | undefined, unit: string): string {
  return v === null || v === undefined || !Number.isFinite(v) ? `--${unit}` : `${Math.round(v)}${unit}`;
}

function Row({ icon, color, label, value }: { icon: IconName; color: string; label: string; value: string }) {
  return (
    <View style={styles.row} accessible accessibilityLabel={`${label}: ${value}`}>
      <View style={styles.rowIcon}><MaterialCommunityIcons name={icon} size={26} color={color} /></View>
      <Text style={styles.rowText}>{label}: {value}</Text>
    </View>
  );
}

export function Dashboard({ onOpenSettings, onOpenAlerts }: { onOpenSettings: () => void; onOpenAlerts: () => void }) {
  const d = useDevice();
  const t = d.telemetry;
  const dim = !d.live;

  const statusLine = (): { text: string; color: string } => {
    if (t && d.live && t.fault !== 'none') return { text: describeFault(t.fault) ?? '', color: colors.red };
    if (t && d.live && t.refillFault !== 'none') return { text: describeRefillFault(t.refillFault) ?? '', color: colors.red };
    if (t && d.live && t.pumpBlock !== 'none') return { text: describeBlock(t.pumpBlock) ?? '', color: colors.amber };
    if (t && d.live && t.pumpOn) return { text: `Bomba ligada · ${t.pumpRemainingS}s restantes`, color: colors.leaf };
    if (t && d.live && t.refillOn) return { text: `Reabastecendo com água da chuva · ${t.refillRemainingS}s no máximo`, color: colors.water };
    // Reservatório baixo e a caixa da chuva vazia: nada vai reabastecer sozinho
    if (t && d.live && t.rainWater === false && t.waterLevel !== null && d.config && t.waterLevel < d.config.waterLowPct)
      return { text: describeRefillBlock('rain_empty') ?? '', color: colors.amber };
    if (d.live && d.dataChannel === 'ble') return { text: 'Bluetooth · conectado', color: colors.muted };
    if (d.live && d.dataChannel === 'mqtt') return { text: 'Wi-Fi/MQTT · conectado', color: colors.muted };
    if (d.link === 'bluetooth_off' && d.mqttState !== 'connected') return { text: 'Bluetooth desligado', color: colors.amber };
    if (d.link === 'connecting' || d.link === 'reconnecting' || d.mqttState === 'connecting' || d.mqttState === 'reconnecting')
      return { text: 'Conectando…', color: colors.muted };
    if (d.stale) return { text: 'Sem dados recentes do ESP32 (valores desatualizados)', color: colors.amber };
    return { text: 'Sem conexão com o ESP32 — veja Ajustes', color: colors.amber };
  };
  const status = statusLine();
  const pumpRunning = !!(t && d.live && t.pumpOn);
  const rb = refillButton(t, d.live, d.busy);
  const showRain = !t || t.rainWater !== null;
  const showSun = !t || t.sunAngle !== null;

  return (
    <View style={styles.root}>
      <View style={styles.header}>
        <Pressable accessibilityRole="button" accessibilityLabel="Notificações" onPress={onOpenAlerts} style={styles.hIcon} hitSlop={8}>
          <MaterialCommunityIcons name="bell-outline" size={24} color={colors.muted} />
          {d.unread > 0 && <View style={styles.dot} />}
        </Pressable>
        <Text style={styles.title} accessibilityRole="header">Domótica</Text>
        <Pressable accessibilityRole="button" accessibilityLabel="Ajustes" onPress={onOpenSettings} style={styles.hIcon} hitSlop={8}>
          <MaterialCommunityIcons name="cog-outline" size={24} color={colors.muted} />
        </Pressable>
      </View>

      <ScrollView contentContainerStyle={styles.body} showsVerticalScrollIndicator={false}>
        <View style={styles.sprout}>
          <MaterialCommunityIcons name="sprout" size={112} color={colors.leaf} />
        </View>

        <View style={[styles.list, dim && { opacity: 0.6 }]}>
          <Row icon="sprout-outline" color={colors.leaf} label="Solo" value={formatValue(t?.soilHumidity, '%')} />
          <Row icon="thermometer" color={colors.heat} label="Temp" value={formatValue(t?.temperature, '°C')} />
          <Row icon="water" color={colors.water} label="Humidade" value={formatValue(t?.airHumidity, '%')} />
          <Row icon="bucket" color={colors.water} label="Nível da Água" value={formatValue(t?.waterLevel, '%')} />
          {showRain && (
            <Row icon="weather-pouring" color={colors.water} label="Caixa da chuva"
              value={t?.rainWater === null || t?.rainWater === undefined ? '--' : t.rainWater ? 'com água' : 'sem água'} />
          )}
          {showSun && <Row icon="white-balance-sunny" color={colors.amber} label="Sol" value={formatSun(t)} />}
        </View>

        <View style={styles.bottom}>
        <Pressable
          accessibilityRole="button"
          accessibilityLabel="Regar Agora"
          accessibilityState={{ disabled: pumpRunning || d.busy }}
          disabled={pumpRunning || d.busy}
          onPress={() => void d.pumpOn()}
          style={({ pressed }) => [styles.water, { opacity: pumpRunning || d.busy ? 0.45 : pressed ? 0.85 : 1 }]}
        >
          <Text style={styles.waterTxt}>Regar Agora</Text>
        </Pressable>

        {!rb.hidden && (
          <Pressable
            accessibilityRole="button"
            accessibilityLabel={rb.label}
            accessibilityState={{ disabled: rb.disabled }}
            disabled={rb.disabled}
            onPress={() => void (rb.running ? d.refillOff() : d.refillOn())}
            style={({ pressed }) => [styles.refill, rb.running && styles.refillOn, { opacity: rb.disabled ? 0.45 : pressed ? 0.85 : 1 }]}
          >
            <MaterialCommunityIcons name={rb.running ? 'stop-circle-outline' : 'water-pump'} size={20} color={colors.water} />
            <Text style={styles.refillTxt}>{rb.label}</Text>
          </Pressable>
        )}

        <Text style={[styles.status, { color: status.color }]} accessibilityLiveRegion="polite">{status.text}</Text>

        {pumpRunning ? (
          <Pressable accessibilityRole="button" accessibilityLabel="Parar a bomba" onPress={() => void d.pumpOff()} style={styles.stop} hitSlop={8}>
            <MaterialCommunityIcons name="stop-circle-outline" size={20} color={colors.red} />
            <Text style={styles.stopTxt}>Parar a bomba</Text>
          </Pressable>
        ) : (
          <View style={styles.stop} />   // reserva o espaço: o botão "Regar Agora" não muda de lugar
        )}
        </View>
      </ScrollView>
    </View>
  );
}

const styles = StyleSheet.create({
  root: { flex: 1 },
  header: { flexDirection: 'row', alignItems: 'center', justifyContent: 'space-between', paddingHorizontal: space.lg, paddingTop: space.sm, minHeight: 52 },
  title: { ...font.header, color: colors.text },
  hIcon: { width: 44, height: 44, alignItems: 'center', justifyContent: 'center' },
  dot: { position: 'absolute', top: 9, right: 9, width: 9, height: 9, borderRadius: 5, backgroundColor: colors.red },
  body: { flexGrow: 1, justifyContent: 'space-between', paddingHorizontal: space.xl, paddingTop: space.xl, paddingBottom: space.xl, gap: space.xl },
  sprout: { alignItems: 'center' },
  list: { gap: space.lg, paddingHorizontal: space.sm },
  bottom: { alignItems: 'stretch' },
  row: { flexDirection: 'row', alignItems: 'center', gap: space.md },
  rowIcon: { width: 34, alignItems: 'center' },
  rowText: { ...font.row, color: colors.text },
  water: { minHeight: 58, borderRadius: radius.md, backgroundColor: colors.leafDeep, alignItems: 'center', justifyContent: 'center' },
  waterTxt: { ...font.button, color: colors.onLeaf },
  refill: { flexDirection: 'row', gap: 8, minHeight: 48, marginTop: space.sm, borderRadius: radius.md, borderWidth: 1.5, borderColor: colors.water, alignItems: 'center', justifyContent: 'center', paddingHorizontal: space.md },
  refillOn: { backgroundColor: 'rgba(77,163,245,0.16)' },
  refillTxt: { ...font.body, color: colors.water, fontWeight: '700' },
  status: { ...font.small, textAlign: 'center', marginTop: space.md, minHeight: 34 },
  stop: { flexDirection: 'row', alignSelf: 'center', alignItems: 'center', gap: 6, paddingVertical: space.sm, paddingHorizontal: space.md, minHeight: 38 },
  stopTxt: { ...font.body, color: colors.red, fontWeight: '600' },
});
