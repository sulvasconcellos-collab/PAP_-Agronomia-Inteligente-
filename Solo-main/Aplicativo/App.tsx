import { MaterialCommunityIcons } from '@expo/vector-icons';
import { StatusBar } from 'expo-status-bar';
import React, { useState } from 'react';
import { Pressable, StyleSheet, Text, View } from 'react-native';
import { SafeAreaProvider, useSafeAreaInsets } from 'react-native-safe-area-context';
import { DeviceProvider, useDevice } from './src/state/DeviceProvider';
import { Toast } from './src/ui/components/Toast';
import { Alerts } from './src/ui/screens/Alerts';
import { Dashboard } from './src/ui/screens/Dashboard';
import { ScanSheet } from './src/ui/screens/ScanSheet';
import { Settings } from './src/ui/screens/Settings';
import { colors, font } from './src/ui/theme';

type Screen = 'home' | 'settings' | 'alerts';

function SubHeader({ title, onBack }: { title: string; onBack: () => void }) {
  return (
    <View style={styles.sub}>
      <Pressable accessibilityRole="button" accessibilityLabel="Voltar" onPress={onBack} style={styles.back} hitSlop={8}>
        <MaterialCommunityIcons name="chevron-left" size={30} color={colors.text} />
      </Pressable>
      <Text style={styles.subTitle} accessibilityRole="header">{title}</Text>
      <View style={styles.back} />
    </View>
  );
}

function Shell() {
  const insets = useSafeAreaInsets();
  const d = useDevice();
  const [screen, setScreen] = useState<Screen>('home');
  const [scan, setScan] = useState(false);

  return (
    <View style={[styles.root, { paddingTop: insets.top, paddingBottom: insets.bottom }]}>
      {screen === 'home' && <Dashboard onOpenSettings={() => setScreen('settings')} onOpenAlerts={() => setScreen('alerts')} />}
      {screen === 'settings' && (
        <>
          <SubHeader title="Ajustes" onBack={() => setScreen('home')} />
          <Settings onOpenScan={() => setScan(true)} onOpenAlerts={() => setScreen('alerts')} />
        </>
      )}
      {screen === 'alerts' && (
        <>
          <SubHeader title="Notificações" onBack={() => setScreen('home')} />
          <Alerts visible />
        </>
      )}

      <Toast toast={d.toast} />
      <ScanSheet visible={scan} onClose={() => setScan(false)} />
    </View>
  );
}

export default function App() {
  return (
    <SafeAreaProvider>
      <StatusBar style="light" />
      <DeviceProvider>
        <Shell />
      </DeviceProvider>
    </SafeAreaProvider>
  );
}

const styles = StyleSheet.create({
  root: { flex: 1, backgroundColor: colors.bg },
  sub: { flexDirection: 'row', alignItems: 'center', justifyContent: 'space-between', paddingHorizontal: 8, minHeight: 52 },
  subTitle: { ...font.header, color: colors.text },
  back: { width: 44, height: 44, alignItems: 'center', justifyContent: 'center' },
});
