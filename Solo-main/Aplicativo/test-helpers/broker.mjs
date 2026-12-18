import { spawn } from 'node:child_process';
import http from 'node:http';
import readline from 'node:readline';
import { Aedes } from 'aedes';
import { WebSocketServer, createWebSocketStream } from 'ws';

const simPath = process.argv[2];
const USER = process.env.MQTT_USER ?? 'app';
const PASS = process.env.MQTT_PASS ?? 'segredo';
const ID = process.env.DEVICE_ID ?? '0123456789abcdef';
const base = `domotica/${ID}`;

const aedes = await Aedes.createBroker({
  authenticate: (_client, username, password, done) => {
    const ok = username === USER && password?.toString() === PASS;
    done(ok ? null : Object.assign(new Error('bad credentials'), { returnCode: 4 }), ok);
  },
});

const server = http.createServer();
const wss = new WebSocketServer({ server, handleProtocols: (protocols) => (protocols.has('mqtt') ? 'mqtt' : false) });
wss.on('connection', (ws, req) => aedes.handle(createWebSocketStream(ws), req));

const publish = (topic, payload, retain = false) =>
  new Promise((resolve) =>
    aedes.publish({ cmd: 'publish', qos: 0, dup: false, topic, payload: Buffer.from(payload), retain }, () => resolve()),
  );

const sim = spawn(simPath, [], { stdio: ['pipe', 'pipe', 'inherit'] });
readline.createInterface({ input: sim.stdout }).on('line', (line) => {
  if (!line.startsWith('{')) return;
  let type = '';
  try { type = JSON.parse(line).type; } catch { return; }
  void publish(`${base}/${type === 'telemetry' ? 'telemetry' : 'resp'}`, line);
});

// comandos que chegam do app pelo broker
aedes.subscribe(`${base}/cmd`, (packet, cb) => {
  sim.stdin.write(`@remote ${packet.payload.toString().trim()}\n`);
  cb();
}, () => {});

server.listen(0, '127.0.0.1', () => {
  void publish(`${base}/status`, 'online', true).then(() => console.log(`READY ${server.address().port}`));
});

readline.createInterface({ input: process.stdin }).on('line', (line) => {
  if (line.startsWith('sim ')) sim.stdin.write(line.slice(4) + '\n');
  else if (line === 'drop') Object.values(aedes.clients).forEach((c) => c.close());
  else if (line.startsWith('status ')) void publish(`${base}/status`, line.slice(7), true);
  else if (line === 'quit') { sim.kill(); process.exit(0); }
});
process.on('exit', () => sim.kill());
