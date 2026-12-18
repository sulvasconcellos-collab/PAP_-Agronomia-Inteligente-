import React, { useEffect } from 'react';
import { ActivityIndicator, FlatList, Modal, Pressable, StyleSheet, Text, View } from 'react-native';
import { useDevice } from '../../state/DeviceProvider';
import { Button } from '../components/Button';
import { colors, font, radius, space } from '../theme';

export function ScanSheet({ visible, onClose }: { visible: boolean; onClose: () => void }) {
  const d = useDevice();

  useEffect(() => {
    if (visible) void d.startScan();
    else void d.stopScan();
  }, [visible]);

  return (
    <Modal visible={visible} transparent animationType="slide" onRequestClose={onClose}>
      <View style={styles.backdrop}>
        <View style={styles.sheet}>
          <Text style={styles.title} accessibilityRole="header">Conectar ao ESP32</Text>
          <Text style={styles.sub}>Ligue o ESP32 e deixe-o perto do celular. Procurando "Domotica-ESP32"…</Text>

          {d.scanning && <ActivityIndicator color={colors.leaf} style={{ marginVertical: space.sm }} />}
          {d.scanError && <Text style={styles.error}>{d.scanError}</Text>}

          <FlatList
            data={d.found}
            keyExtractor={(x) => x.id}
            style={{ maxHeight: 260 }}
            ListEmptyComponent={!d.scanning && !d.scanError ? <Text style={styles.sub}>Nenhum dispositivo encontrado.</Text> : undefined}
            renderItem={({ item }) => (
              <Pressable
                accessibilityRole="button"
                style={styles.item}
                onPress={async () => { await d.connectTo(item); onClose(); }}
              >
                <View style={{ flex: 1 }}>
                  <Text style={styles.itemName}>{item.name}</Text>
                  <Text style={styles.sub}>{item.id}</Text>
                </View>
                <Text style={styles.sub}>{item.rssi !== null ? `${item.rssi} dBm` : ''}</Text>
              </Pressable>
            )}
          />

          <View style={{ flexDirection: 'row', gap: space.sm }}>
            <View style={{ flex: 1 }}><Button variant="ghost" title="Procurar de novo" onPress={() => void d.startScan()} /></View>
            <View style={{ flex: 1 }}><Button title="Fechar" onPress={onClose} /></View>
          </View>
        </View>
      </View>
    </Modal>
  );
}

const styles = StyleSheet.create({
  backdrop: { flex: 1, backgroundColor: 'rgba(0,0,0,0.55)', justifyContent: 'flex-end' },
  sheet: { backgroundColor: colors.surface, borderTopLeftRadius: radius.lg, borderTopRightRadius: radius.lg, padding: space.lg, gap: space.md },
  title: { ...font.h2, color: colors.text },
  sub: { ...font.small, color: colors.muted },
  error: { ...font.body, color: colors.red },
  item: { flexDirection: 'row', alignItems: 'center', padding: space.md, borderRadius: radius.sm, backgroundColor: colors.surfaceHi, marginBottom: space.sm, minHeight: 56 },
  itemName: { ...font.body, color: colors.text, fontWeight: '600' },
});
