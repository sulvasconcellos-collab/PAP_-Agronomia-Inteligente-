import React from 'react';
import { StyleSheet, Text, View } from 'react-native';
import { useSafeAreaInsets } from 'react-native-safe-area-context';
import { Toast as T } from '../../state/DeviceProvider';
import { colors, font, radius } from '../theme';

export function Toast({ toast }: { toast: T | null }) {
  const insets = useSafeAreaInsets();
  if (!toast) return null;
  const c = toast.kind === 'error' ? colors.red : toast.kind === 'ok' ? colors.leaf : colors.water;
  return (
    <View pointerEvents="none" style={[styles.wrap, { bottom: 24 + insets.bottom }]}>
      <View style={[styles.box, { borderColor: c }]} accessibilityLiveRegion="polite">
        <Text style={styles.txt}>{toast.text}</Text>
      </View>
    </View>
  );
}

const styles = StyleSheet.create({
  wrap: { position: 'absolute', left: 16, right: 16, alignItems: 'center' },
  box: { backgroundColor: colors.surfaceHi, borderWidth: 1, borderRadius: radius.md, paddingVertical: 12, paddingHorizontal: 16 },
  txt: { ...font.body, color: colors.text, textAlign: 'center' },
});
