import * as Notifications from 'expo-notifications';
import { Platform } from 'react-native';
import { AppNotification } from './engine';

const CHANNEL_ID = 'domotica-alertas';
let configured = false;

export async function setupNotifications(): Promise<boolean> {
  if (!configured) {
    Notifications.setNotificationHandler({
      handleNotification: async () => ({
        shouldShowBanner: true,
        shouldShowList: true,
        shouldPlaySound: true,
        shouldSetBadge: false,
      }),
    });
    if (Platform.OS === 'android') {
      await Notifications.setNotificationChannelAsync(CHANNEL_ID, {
        name: 'Alertas da irrigação',
        importance: Notifications.AndroidImportance.HIGH,
        vibrationPattern: [0, 250, 150, 250],
      });
    }
    configured = true;
  }
  const cur = await Notifications.getPermissionsAsync();
  if (cur.granted) return true;
  const req = await Notifications.requestPermissionsAsync();
  return req.granted;
}

export async function permissionGranted(): Promise<boolean> {
  return (await Notifications.getPermissionsAsync()).granted;
}

export async function showSystemNotification(n: AppNotification): Promise<void> {
  try {
    await Notifications.scheduleNotificationAsync({
      content: {
        title: `Domótica — ${n.level}`,
        body: n.message,
        data: { kind: n.kind },
        ...(Platform.OS === 'android' ? { channelId: CHANNEL_ID } : {}),
      } as Notifications.NotificationContentInput,
      trigger: null,
    });
  } catch {
    // Sem permissão/plataforma sem suporte: o aviso continua no histórico do app.
  }
}
