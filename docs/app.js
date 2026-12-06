// app.js - start-up, PIN screen, header, tabs and the glue between the link and the views.
//
// Data flow: link events -> ST.app (shared state) -> every view's onStatus / onLive / onLog.
// URL options: ?pin=1234 connects at once, ?demo=1 uses the built-in fake device (no broker).
(function () {
  'use strict';
  const ST = window.ST, $ = ST.$;
  const params = new URLSearchParams(location.search);
  const demo = params.get('demo') === '1';

  const app = (ST.app = {
    link: null, pin: null, status: null, live: null, log: [], tab: 'live', demo,
    lastLiveAt: 0, retryAt: 0, inDashboard: false, switchPin
  });
  const views = () => Object.values(ST.views);
  const call = (name, arg) => views().forEach((v) => { if (v[name]) { try { v[name](arg); } catch (e) { console.error(name, e); } } });

  // ---------- PIN screen ----------
  const boxes = Array.from(document.querySelectorAll('.pin-boxes input'));
  function pinValue() { return boxes.map((b) => b.value).join(''); }
  function setPinBoxes(p) { boxes.forEach((b, i) => { b.value = (p || '')[i] || ''; }); }
  function pinMsg(text, cls) { const m = $('pin-msg'); m.textContent = text; m.className = cls || ''; }

  function setupPinBoxes() {
    boxes.forEach((b, i) => {
      b.addEventListener('input', () => {
        const digits = b.value.replace(/\D/g, '');
        if (digits.length > 1) {                                   // paste or autofill of several digits
          digits.slice(0, 4 - i).split('').forEach((d, j) => { boxes[i + j].value = d; });
          boxes[Math.min(3, i + digits.length)].focus();
        } else b.value = digits;
        if (digits && i < 3) boxes[i + 1].focus();
      });
      b.addEventListener('keydown', (e) => {
        if (e.key === 'Backspace' && !b.value && i > 0) { boxes[i - 1].focus(); boxes[i - 1].value = ''; }
        if (e.key === 'ArrowLeft' && i > 0) boxes[i - 1].focus();
        if (e.key === 'ArrowRight' && i < 3) boxes[i + 1].focus();
      });
      b.addEventListener('focus', () => b.select());
    });
    $('pin-form').addEventListener('submit', (e) => {
      e.preventDefault();
      const p = pinValue();
      if (!/^\d{4}$/.test(p)) { pinMsg('Enter all 4 digits of the PIN.', 'err'); return; }
      // A real PIN must never be paired inside demo mode (the fake device would answer to any PIN):
      // reload the page without ?demo=1 so the real broker link is used.
      if (demo) { location.href = location.pathname + '?pin=' + p; return; }
      connect(p);
    });
    $('pin-cancel').addEventListener('click', () => { app.link.disconnect(); pinMsg(''); $('pin-cancel').hidden = true; $('pin-go').disabled = false; });
    $('broker-default').textContent = ST.BROKER_DEFAULT;
    const fill = () => { $('pin-broker').value = ST.broker.url; $('pin-buser').value = ST.broker.user; $('pin-bpass').value = ST.broker.pass; };
    fill();
    $('pin-bsave').addEventListener('click', () => {
      const err = ST.broker.save($('pin-broker').value, $('pin-buser').value, $('pin-bpass').value);
      $('pin-berr').textContent = err || '';
      if (!err) ST.toast('Broker saved', false);
    });
    $('pin-breset').addEventListener('click', () => { ST.broker.reset(); fill(); $('pin-berr').textContent = ''; });
  }

  function connect(pin) {
    app.pin = pin;
    app.status = null; app.live = null; app.log = []; app.logAsked = false;
    ST.store.set('st_pin', pin);
    pinMsg(demo ? 'Starting demo...' : 'Connecting to the broker...');
    $('pin-go').disabled = true; $('pin-cancel').hidden = false;
    app.link.connect(pin);
  }

  function switchPin(newPin) {                 // device generated a new PIN: follow it
    ST.toast('New PIN: ' + newPin, false);
    $('h-pin').textContent = newPin;
    connect(String(newPin));
    showDashboard();                           // stay in the dashboard while it reconnects
  }

  // ---------- dashboard ----------
  function showDashboard() {
    app.inDashboard = true;
    $('pin-screen').hidden = true; $('app').hidden = false;
    $('h-pin').textContent = app.pin;
    $('demo-chip').hidden = !demo;
    demoNote();
    $('pin-go').disabled = false; $('pin-cancel').hidden = true;
    call('show');
  }
  // Persistent, clickable strip so fake data can never be mistaken for a real device.
  function demoNote() {
    if (!demo || $('demo-note')) return;
    const n = document.createElement('a');
    n.id = 'demo-note'; n.href = location.pathname;
    n.textContent = 'DEMO MODE: this is fake data, not your ESP32. Tap here to leave the demo and enter your real PIN.';
    $('banner').insertAdjacentElement('beforebegin', n);
  }
  function showPinScreen() {
    app.inDashboard = false;
    $('app').hidden = true; $('pin-screen').hidden = false;
    $('pin-go').disabled = false; $('pin-cancel').hidden = true;
    setPinBoxes(demo ? '' : app.pin);
    if (demo) pinMsg('Demo mode (fake data). Type your ESP32\'s PIN and press Connect to leave the demo and use the real device.', 'warn');
  }

  function setTab(name) {
    app.tab = name;
    document.querySelectorAll('#tabs button').forEach((b) => b.classList.toggle('on', b.dataset.t === name));
    document.querySelectorAll('.tab').forEach((s) => s.classList.toggle('on', s.id === 't-' + name));
    if (ST.views[name]) ST.views[name].show && ST.views[name].show();
    window.scrollTo(0, 0);
  }

  const WARN_TEXT = {
    clip: ['ADC clipping', 1], fs: ['Sample-rate mismatch', 0], low: ['Low signal', 0], noi: ['No current', 0],
    alloc: ['FFT size reduced (RAM)', 0], adc: ['ADC error', 1]
  };
  function renderWarnings() {
    const w = $('warns');
    w.textContent = '';
    const lv = app.live;
    if (!lv) { w.appendChild(ST.el('span', 'Waiting for the first measurement...', 'warn-chip')); return; }
    (lv.warnings || []).forEach((k) => { const t = WARN_TEXT[k] || [k, 0]; w.appendChild(ST.el('span', t[0], 'warn-chip' + (t[1] ? ' err' : ''))); });
    if (lv.hold) w.appendChild(ST.el('span', 'HOLD', 'warn-chip'));
    if (lv.cal_busy) w.appendChild(ST.el('span', 'Measuring zero...', 'warn-chip'));
  }

  function renderHeader() {
    const link = app.link, st = app.status;
    const brk = $('dot-brk'), dev = $('dot-dev');
    brk.className = 'dot ' + (link.state === 'connected' ? 'ok' : link.state === 'closed' ? 'bad' : 'warn');
    $('h-brk').textContent = demo ? 'demo' : link.state === 'connected' ? 'broker' : link.state;
    dev.className = 'dot ' + (st ? (st.online ? 'ok' : 'bad') : '');
    $('h-dev').textContent = st ? (st.online ? 'device online' : 'device offline') : 'device ?';
    $('h-rssi').textContent = st && st.online && st.rssi ? `Wi-Fi ${st.rssi} dBm` : '';
    const banner = $('banner');
    if (link.state === 'reconnecting') {
      const secs = Math.max(0, Math.ceil((app.retryAt - performance.now()) / 1000));
      banner.textContent = `Broker connection lost. Retrying in ${secs} s (attempt ${link.attempt})...`;
      banner.hidden = false;
    } else if (st && !st.online && link.state === 'connected') {
      banner.textContent = 'The device went offline (it may be rebooting or lost Wi-Fi). Waiting for it...';
      banner.hidden = false;
    } else banner.hidden = true;
  }

  // Data age: time since the last live message arrived in THIS browser.
  function renderAge() {
    const a = $('age');
    if (!app.lastLiveAt) { a.textContent = 'no data yet'; a.className = 'bad'; return; }
    const s = (performance.now() - app.lastLiveAt) / 1000;
    a.textContent = `${s.toFixed(1)} s ago`;
    a.className = s > 5 ? 'bad' : s > 2 ? 'warn' : 'ok';
    document.getElementById('live-wrap').classList.toggle('stale', s > 5);
    renderHeader();                             // keeps the retry countdown ticking
  }

  // ---------- link events ----------
  function wire(link) {
    link.on('conn', (c) => {
      if (c.state === 'reconnecting') app.retryAt = performance.now() + (c.delay || 0);
      if (!app.inDashboard) {
        if (c.state === 'connected') pinMsg(`Connected. Looking for device ${app.pin}...`);
        else if (c.state === 'reconnecting') pinMsg(`Cannot reach the broker${c.error ? ' (' + c.error + ')' : ''}. Retrying in ${Math.ceil(c.delay / 1000)} s...`, 'warn');
        else if (c.state === 'closed' && c.error) pinMsg(c.error, 'err');
      }
      renderHeader();
      call('onConn', c);
    });
    link.on('status', (st) => {
      app.status = st;
      if (st.online) {
        if (!app.inDashboard) showDashboard();
        if (!app.logAsked) { app.logAsked = true; app.link.send('log_get').catch(() => { app.logAsked = false; }); }   // 'log' is not retained
      } else if (!app.inDashboard) {
        const seen = ST.store.get('st_seen_' + app.pin, '');
        const when = seen ? ` (last seen on this browser ${new Date(Number(seen)).toLocaleString()})` : '';
        pinMsg(`Device ${app.pin} is offline${when}. Waiting for it to come online...`, 'warn');
      }
      renderHeader(); renderWarnings();
      call('onStatus', st);
    });
    link.on('live', (lv) => {
      app.live = lv; app.lastLiveAt = performance.now();
      if (!app.seenSaved || performance.now() - app.seenSaved > 10000) { app.seenSaved = performance.now(); ST.store.set('st_seen_' + app.pin, String(Date.now())); }
      renderWarnings(); renderAge();
      call('onLive', lv);
    });
    link.on('log', (m) => {
      if (m.start === 0) app.log = [];
      (m.rows || []).forEach((r, i) => { app.log[(m.start || 0) + i] = r; });
      if (typeof m.total === 'number') app.log.length = Math.min(app.log.length, m.total);
      call('onLog', app.log);
    });
    link.on('nodevice', () => {
      if (!app.inDashboard) pinMsg(`No device with PIN ${app.pin} found. Check the PIN on the Serial Monitor and that the ESP32 is on Wi-Fi. Still waiting...`, 'err');
    });
  }

  // ---------- start ----------
  function start() {
    app.link = demo ? new ST.DemoLink() : new ST.Link();
    wire(app.link);
    setupPinBoxes();
    document.querySelectorAll('#tabs button').forEach((b) => b.addEventListener('click', () => setTab(b.dataset.t)));
    $('disc').addEventListener('click', () => {
      app.link.disconnect();
      app.status = null; app.live = null; app.lastLiveAt = 0;
      showPinScreen();
      if (!demo) pinMsg('');
    });
    call('init');
    window.addEventListener('resize', () => { ST.views.live.redraw(); if (app.tab === 'log') ST.views.log.show(); });
    document.addEventListener('visibilitychange', () => { if (!document.hidden) ST.views.live.redraw(); });
    setInterval(() => { if (app.inDashboard) renderAge(); }, 250);

    const urlPin = params.get('pin');
    const saved = ST.store.get('st_pin', '');
    if (demo) connect(urlPin && /^\d{4}$/.test(urlPin) ? urlPin : '4821');
    else if (urlPin && /^\d{4}$/.test(urlPin)) { setPinBoxes(urlPin); connect(urlPin); }
    else { setPinBoxes(saved); (pinValue().length === 4 ? $('pin-go') : boxes[0]).focus(); }
  }

  start();
})();
