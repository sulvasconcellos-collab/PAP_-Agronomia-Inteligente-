import { DeviceSession } from '../protocol/session';
import { Ack, Command, DeviceMessage, LOCAL_ONLY_COMMANDS, Telemetry } from '../protocol/types';

export type Channel = 'ble' | 'mqtt';
export type ConnectionMode = 'auto' | 'ble' | 'mqtt';

export interface ChannelLink {
  session: DeviceSession;
  isUp(): boolean;
}

export const STALE_MS: Record<Channel, number> = { ble: 8000, mqtt: 15000 };

export class LinkManager {
  private mode: ConnectionMode = 'auto';
  private lastAt: Record<Channel, number | null> = { ble: null, mqtt: null };
  private lastSeq = -1;
  private lastUptime = 0;
  private listeners = new Set<(m: DeviceMessage, via: Channel) => void>();
  private offs: Array<() => void> = [];

  constructor(
    private links: Record<Channel, ChannelLink>,
    private now: () => number = Date.now,
  ) {
    (['ble', 'mqtt'] as Channel[]).forEach((ch) => {
      this.offs.push(this.links[ch].session.onMessage((m) => this.receive(m, ch)));
    });
  }

  dispose(): void { this.offs.forEach((o) => o()); this.offs = []; }

  setMode(m: ConnectionMode): void { this.mode = m; }
  getMode(): ConnectionMode { return this.mode; }

  onMessage(cb: (m: DeviceMessage, via: Channel) => void): () => void {
    this.listeners.add(cb);
    return () => this.listeners.delete(cb);
  }

  private receive(m: DeviceMessage, via: Channel): void {
    if (m.type === 'telemetry') {
      this.lastAt[via] = this.now();
      const t: Telemetry = m;
      const older = t.seq <= this.lastSeq && t.uptimeS <= this.lastUptime && this.lastUptime - t.uptimeS <= 10;
      if (older) return;
      this.lastSeq = t.seq;
      this.lastUptime = t.uptimeS;
    }
    this.listeners.forEach((l) => l(m, via));
  }

  fresh(ch: Channel): boolean {
    const at = this.lastAt[ch];
    return at !== null && this.now() - at <= STALE_MS[ch];
  }

  lastTelemetryAt(): number | null {
    const a = this.lastAt.ble, b = this.lastAt.mqtt;
    if (a === null) return b;
    if (b === null) return a;
    return Math.max(a, b);
  }

  active(): Channel | null {
    const up = (ch: Channel) => this.links[ch].isUp();
    if (this.mode === 'ble') return up('ble') ? 'ble' : null;
    if (this.mode === 'mqtt') return up('mqtt') ? 'mqtt' : null;
    if (up('ble') && this.fresh('ble')) return 'ble';
    if (up('mqtt') && this.fresh('mqtt')) return 'mqtt';
    if (up('ble')) return 'ble';
    if (up('mqtt')) return 'mqtt';
    return null;
  }

  live(): boolean {
    const ok = (ch: Channel) => this.links[ch].isUp() && this.fresh(ch);
    if (this.mode === 'ble') return ok('ble');
    if (this.mode === 'mqtt') return ok('mqtt');
    return ok('ble') || ok('mqtt');
  }

  dataChannel(): Channel | null {
    const ch = this.active();
    if (ch && this.fresh(ch)) return ch;
    if (this.mode === 'auto') {
      if (this.links.ble.isUp() && this.fresh('ble')) return 'ble';
      if (this.links.mqtt.isUp() && this.fresh('mqtt')) return 'mqtt';
    }
    return null;
  }

  async sendCommand(cmd: Command): Promise<Ack> {
    if (LOCAL_ONLY_COMMANDS.includes(cmd.command)) {
      if (!this.links.ble.isUp()) throw new Error('ble_required');
      return this.links.ble.session.sendCommand(cmd);
    }
    const first = this.active();
    if (!first) throw new Error('not_connected');
    try {
      return await this.links[first].session.sendCommand(cmd);
    } catch (e) {
      const other: Channel = first === 'ble' ? 'mqtt' : 'ble';
      if (this.mode === 'auto' && this.links[other].isUp()) return this.links[other].session.sendCommand(cmd);
      throw e;
    }
  }
}
