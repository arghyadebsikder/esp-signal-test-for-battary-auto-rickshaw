// Tiny local MQTT broker with a WebSocket listener, for testing the website without internet.
//   NODE_PATH=<dir with aedes + ws> node tools/local_broker.js [port]     (default ws://localhost:9001/mqtt)
const { Aedes } = require('aedes');
const http = require('http');
const WebSocket = require('ws');
const port = Number(process.argv[2] || 9001);
(async () => {
const aedes = await Aedes.createBroker();
const server = http.createServer();
const wss = new WebSocket.Server({ server, path: '/mqtt', handleProtocols: (p) => (p.has ? (p.has('mqtt') ? 'mqtt' : false) : 'mqtt') });
wss.on('connection', (ws) => {
  const stream = WebSocket.createWebSocketStream(ws);
  aedes.handle(stream);
});
server.listen(port, () => console.log(`broker ws://localhost:${port}/mqtt`));
})();
process.on('SIGTERM', () => process.exit(0));
