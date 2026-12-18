// Sessão com o ESP32: remonta linhas, entrega mensagens e correlaciona comandos com seus "ack".
import { buildCommandLine, LineAssembler, parseMessage } from './codec';
import { Ack, Command, DeviceMessage } from './types';

export interface Transport {
  write(text: string): Promise<void>;
}

interface Pending {
  resolve: (a: Ack) => void;
  reject: (e: Error) => void;
  timer: ReturnType<typeof setTimeout>;
}

export class DeviceSession {
  private assembler = new LineAssembler();
  private nextId = 1;
  private pending = new Map<number, Pending>();
  private listeners = new Set<(m: DeviceMessage) => void>();

  constructor(private transport: Transport, private timeoutMs = 5000) {}

  onMessage(cb: (m: DeviceMessage) => void): () => void {
    this.listeners.add(cb);
    return () => this.listeners.delete(cb);
  }

  feed(text: string): void {
    for (const line of this.assembler.push(text)) {
      const msg = parseMessage(line);
      if (!msg) continue;
      if (msg.type === 'ack' && msg.id !== null) {
        const p = this.pending.get(msg.id);
        if (p) {
          clearTimeout(p.timer);
          this.pending.delete(msg.id);
          p.resolve(msg);
        }
      }
      this.listeners.forEach((l) => l(msg));
    }
  }

  sendCommand(cmd: Command): Promise<Ack> {
    const id = this.nextId;
    this.nextId = this.nextId >= 2147483000 ? 1 : this.nextId + 1;
    const line = buildCommandLine(cmd, id);
    return new Promise<Ack>((resolve, reject) => {
      const timer = setTimeout(() => {
        this.pending.delete(id);
        reject(new Error('timeout'));
      }, this.timeoutMs);
      this.pending.set(id, { resolve, reject, timer });
      this.transport.write(line).catch(() => {
        const p = this.pending.get(id);
        if (p) {
          clearTimeout(p.timer);
          this.pending.delete(id);
          p.reject(new Error('not_connected'));
        }
      });
    });
  }

  reset(reason = 'not_connected'): void {
    this.assembler.reset();
    this.pending.forEach((p) => {
      clearTimeout(p.timer);
      p.reject(new Error(reason));
    });
    this.pending.clear();
  }
}
