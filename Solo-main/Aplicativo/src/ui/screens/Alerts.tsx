import { MaterialCommunityIcons } from '@expo/vector-icons';
import React, { useEffect } from 'react';
import { FlatList, StyleSheet, Text, View } from 'react-native';
import { AppNotification, Level } from '../../notifications/engine';
import { useDevice } from '../../state/DeviceProvider';
import { Button } from '../components/Button';
import { colors, font, radius, space } from '../theme';

const LEVEL: Record<Level, { color: string; icon: 'alert-circle-outline' | 'information-outline' | 'alert-outline' }> = {
  'ALERTA': { color: colors.red, icon: 'alert-circle-outline' },
  'INFORMAÇÃO': { color: colors.water, icon: 'information-outline' },
  'ATENÇÃO': { color: colors.amber, icon: 'alert-outline' },
};

const when = (ts: number) =>
  new Date(ts).toLocaleString('pt-BR', { day: '2-digit', month: '2-digit', hour: '2-digit', minute: '2-digit' });

function Row({ n }: { n: AppNotification }) {
  const l = LEVEL[n.level];
  return (
    <View style={[styles.row, { borderLeftColor: l.color }]} accessible accessibilityLabel={`${n.level}. ${n.message}. ${when(n.timestamp)}`}>
      <MaterialCommunityIcons name={l.icon} size={26} color={l.color} />
      <View style={{ flex: 1, gap: 2 }}>
        <Text style={[styles.level, { color: l.color }]}>{n.level}</Text>
        <Text style={styles.msg}>{n.message}</Text>
        <Text style={styles.time}>{when(n.timestamp)}</Text>
      </View>
    </View>
  );
}

export function Alerts({ visible }: { visible: boolean }) {
  const d = useDevice();
  useEffect(() => { if (visible) d.markAllRead(); }, [visible, d.notifications.length]);

  return (
    <View style={styles.wrap}>
      {d.notifications.length > 0 && (
        <View style={styles.header}><Button small variant="ghost" title="Limpar histórico" onPress={d.clearHistory} /></View>
      )}

      {!d.osNotificationsAllowed && (
        <View style={styles.perm}>
          <Text style={styles.permTxt}>Os avisos do sistema estão desativados. Você ainda os vê aqui, mas não com o celular bloqueado.</Text>
          <Button small title="Ativar avisos" onPress={() => void d.requestNotificationPermission()} />
        </View>
      )}

      <FlatList
        data={d.notifications}
        keyExtractor={(n) => n.id}
        renderItem={({ item }) => <Row n={item} />}
        contentContainerStyle={{ gap: space.sm, paddingBottom: 40 }}
        ListEmptyComponent={
          <Text style={styles.empty}>
            Nada por aqui ainda. Os avisos aparecem quando a umidade do solo ou o nível do reservatório mudarem.
          </Text>
        }
      />
    </View>
  );
}

const styles = StyleSheet.create({
  wrap: { flex: 1, padding: space.lg, gap: space.md },
  header: { flexDirection: 'row', alignItems: 'center', justifyContent: 'flex-end' },
  title: { ...font.title, color: colors.text },
  row: { flexDirection: 'row', gap: space.md, backgroundColor: colors.surface, borderRadius: radius.md, padding: space.md, borderLeftWidth: 4 },
  level: { ...font.small, fontWeight: '700' },
  msg: { ...font.body, color: colors.text },
  time: { ...font.small, color: colors.muted },
  empty: { ...font.body, color: colors.muted, textAlign: 'center', marginTop: 60, paddingHorizontal: space.lg },
  perm: { backgroundColor: colors.surface, borderRadius: radius.md, padding: space.md, gap: space.sm, borderWidth: 1, borderColor: colors.line },
  permTxt: { ...font.small, color: colors.text },
});
