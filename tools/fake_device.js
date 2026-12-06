// Fake ESP32 for testing the website against a REAL MQTT broker (no hardware needed).
// It reuses the demo generator from docs/demo.js and speaks the same topics as the firmware.
//   NODE_PATH=<dir with the mqtt package> node tools/fake_device.js [pin] [broker-url] [--mute]
//   defaults: pin 9999, wss://broker.hivemq.com:8884/mqtt.   --mute: never answers commands.
// Install the dependency once with:  npm i mqtt   (any directory; point NODE_PATH at its node_modules)
const mqtt = require('mqtt');
global.window = { ST: {} };
global.performance = global.performance || require('perf_hooks').performance;
require('../docs/demo.js');

const args = process.argv.slice(2).filter((a) => !a.startsWith('--'));
const mute = process.argv.includes('--mute');
const pin = args[0] || '9999';
const url = args[1] || 'wss://broker.hivemq.com:8884/mqtt';
const root = `rkbsig/v1/${pin}`;
const mac = 'FAKE' + pin.padStart(8, '0');

const dev = new window.ST.DemoLink();
const client = mqtt.connect(url, {
  clientId: 'fakedev-' + mac, clean: true, reconnectPeriod: 2000,
  will: { topic: `${root}/status`, payload: JSON.stringify({ online: false, mac }), qos: 1, retain: true }
});
const pub = (name, obj, retain) => client.publish(`${root}/${name}`, JSON.stringify(obj), { qos: 0, retain: !!retain });

dev.on('status', (s) => pub('status', Object.assign(s, { mac, pin: Number(pin) }), true));
dev.on('live', (l) => pub('live', l, false));
dev.on('log', (l) => pub('log', l, false));

client.on('connect', () => {
  console.log(`fake device ${pin} connected to ${url}`);
  client.subscribe(`${root}/cmd`);
  dev.connect(pin);                         // (re)publishes status + log, restarts live
});
client.on('error', (e) => console.error('mqtt error:', e.message));
client.on('message', async (topic, payload) => {
  let cmd;
  try { cmd = JSON.parse(payload.toString()); } catch (e) { return; }
  if (mute) { console.log('muted, ignoring', cmd.op); return; }
  try {
    const ack = await dev.send(cmd.op, cmd);
    pub('ack', Object.assign({ id: cmd.id, op: cmd.op }, ack));
    if (ack.pin) console.log('new PIN requested (ignored by fake device):', ack.pin);
  } catch (e) {
    pub('ack', { id: cmd.id, op: cmd.op, ok: false, msg: e.message });
  }
});
process.on('SIGTERM', () => process.exit(0));
