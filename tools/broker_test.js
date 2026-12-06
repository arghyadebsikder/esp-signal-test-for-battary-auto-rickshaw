// End-to-end test of the website's REAL link code (not demo mode) against a local MQTT broker
// and fake devices. Needs: playwright (Node), Chrome, and a directory with `aedes ws mqtt`
// installed (npm i aedes ws mqtt).  tools/dev_server.sh must be running (port 8000).
//   BROKER_MODULES=/tmp/broker/node_modules NODE_PATH=/opt/node-tools/node_modules node tools/broker_test.js
const { chromium } = require('playwright');
const { spawn } = require('child_process');
const path = require('path');
const fs = require('fs');

const mods = process.env.BROKER_MODULES || '/tmp/broker/node_modules';
const site = process.env.SITE || 'http://localhost:8000/';
const brokerUrl = 'ws://localhost:9001/mqtt';
const outDir = path.join(__dirname, 'screenshots');
fs.mkdirSync(outDir, { recursive: true });
let failures = 0;
const check = (ok, msg) => { console.log((ok ? 'ok   ' : 'FAIL ') + msg); if (!ok) failures++; };
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
const procs = [];
function run(script, args) {
  const p = spawn('node', [path.join(__dirname, script), ...args], { env: Object.assign({}, process.env, { NODE_PATH: mods }), stdio: 'ignore' });
  procs.push(p);
  return p;
}
const stop = (p) => new Promise((r) => { p.once('exit', r); p.kill('SIGKILL'); });

(async () => {
  let broker = run('local_broker.js', ['9001']);
  await sleep(1500);
  const dev = run('fake_device.js', ['9999', brokerUrl]);
  const muted = run('fake_device.js', ['9998', brokerUrl, '--mute']);
  await sleep(1500);

  const browser = await chromium.launch({ executablePath: '/usr/bin/google-chrome', args: ['--no-sandbox'] });
  const ctx = await browser.newContext({ viewport: { width: 390, height: 844 } });
  await ctx.addInitScript((u) => { localStorage.setItem('st_broker', u); }, brokerUrl);
  const page = await ctx.newPage();
  const errors = [];
  page.on('pageerror', (e) => errors.push(e.message));
  page.on('console', (m) => { if (m.type() === 'error' && !/WebSocket connection|ERR_CONNECTION_REFUSED/.test(m.text())) errors.push(m.text()); });

  // 1. wrong PIN -> "no device" message
  await page.goto(site + '?pin=1234');
  await page.waitForFunction(() => /No device with PIN 1234/.test(document.getElementById('pin-msg').textContent), null, { timeout: 12000 });
  check(true, 'unknown PIN shows "No device with PIN 1234 found"');
  await page.screenshot({ path: path.join(outDir, 'broker-nodevice.png') });

  // 2. right PIN -> dashboard with live data
  await page.goto(site + '?pin=9999');
  await page.waitForSelector('#app:not([hidden])', { timeout: 10000 });
  await page.waitForFunction(() => document.getElementById('v-hz').textContent !== '--', null, { timeout: 8000 });
  check((await page.textContent('#h-dev')) === 'device online', 'real link: dashboard shows device online');
  check(/updated [0-2]\.\d s ago/.test(await page.textContent('#age')), `data age indicator: ${await page.textContent('#age')}`);
  await page.waitForFunction(() => document.querySelectorAll('#logbody tr').length > 0, null, { timeout: 5000 }).catch(() => {});

  // 3. command + ack over MQTT (record a point)
  await page.click('#tabs button[data-t=log]');
  await page.fill('#r-thr', '40'); await page.fill('#r-tach', '3000'); await page.fill('#r-note', 'via broker');
  const before = await page.locator('#logbody tr').count();
  await page.click('#rec');
  await page.waitForFunction((n) => document.querySelectorAll('#logbody tr').length > n, before, { timeout: 15000 });
  check(true, `record command acked and the log row arrived over MQTT (${before} -> ${before + 1})`);

  // 4. settings roundtrip
  await page.click('#tabs button[data-t=set]');
  await page.fill('#t-fmax', '7000'); await page.click('#set-save');
  await page.waitForFunction(() => /saved/.test(document.getElementById('toast').textContent), null, { timeout: 5000 });
  await sleep(500);
  check((await page.inputValue('#t-fmax')) === '7000', 'settings saved and echoed back in status');

  // 5. broker restart -> banner, backoff, automatic recovery
  await page.click('#tabs button[data-t=live]');
  await stop(broker);
  await page.waitForFunction(() => !document.getElementById('banner').hidden && /Retrying in/.test(document.getElementById('banner').textContent), null, { timeout: 15000 });
  check(true, `broker down: banner "${await page.textContent('#banner')}"`);
  await page.screenshot({ path: path.join(outDir, 'broker-reconnecting.png') });
  broker = run('local_broker.js', ['9001']);
  await page.waitForFunction(() => document.getElementById('banner').hidden, null, { timeout: 30000 });
  await page.waitForFunction(() => /updated [0-2]\.\d s ago/.test(document.getElementById('age').textContent), null, { timeout: 15000 });
  check(true, 'page reconnected by itself and live data flows again');

  // 6. command to a device that never answers -> timeout error toast
  await sleep(4000);                         // let the fake devices reconnect to the restarted broker
  await page.goto(site + '?pin=9998');
  await page.waitForSelector('#app:not([hidden])', { timeout: 20000 }).catch(async () => { console.log('pin-msg: ' + (await page.textContent('#pin-msg'))); throw new Error('9998 dashboard did not open'); });
  await page.click('#tabs button[data-t=cal]');
  await page.click('#zero'); await page.click('#m-yes');
  await page.waitForFunction(() => /No reply from the device/.test(document.getElementById('toast').textContent), null, { timeout: 8000 });
  check(true, 'unanswered command ends in a timeout error toast after 5 s');

  // 7. device dies (LWT) -> offline banner, commands refused
  await page.goto(site + '?pin=9999');
  await page.waitForSelector('#app:not([hidden])', { timeout: 10000 });
  await stop(dev);
  await page.waitForFunction(() => document.getElementById('h-dev').textContent === 'device offline', null, { timeout: 10000 }).catch(() => {});
  const offline = (await page.textContent('#h-dev')) === 'device offline';
  check(offline, 'device killed: header shows offline (broker may need a keepalive to notice a hard kill)');
  check(errors.length === 0, 'no unexpected console errors' + (errors.length ? ': ' + errors.join(' | ') : ''));

  await browser.close();
  procs.forEach((p) => p.kill('SIGKILL'));
  console.log(failures ? `\n${failures} check(s) FAILED` : '\nALL BROKER CHECKS PASSED');
  process.exit(failures ? 1 : 0);
})().catch((e) => { console.error(e); procs.forEach((p) => p.kill('SIGKILL')); process.exit(2); });
