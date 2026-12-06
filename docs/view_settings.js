// view_settings.js - the Settings tab: acquisition, pass criteria, device actions, broker.
(function () {
  'use strict';
  const ST = window.ST, $ = ST.$;
  const F = () => $('f-set');

  function fillBroker() {
    $('b-url').value = ST.broker.url; $('b-user').value = ST.broker.user; $('b-pass').value = ST.broker.pass;
  }

  // Cross-field checks the firmware also enforces (it would silently clamp otherwise).
  function checkBand(v) {
    if (v.fmax < v.fmin + 200) return 'Search band max must be at least 200 Hz above min.';
    if (v.fmax > v.fs / 2 - 200) return `Search band max must be below ${v.fs / 2 - 200} Hz (half the sample rate minus 200).`;
    return '';
  }

  function action(btn, text, ok, op) {
    btn.addEventListener('click', async () => {
      if (!(await ST.ask(text, ok))) return;
      const ack = await ST.run(btn, () => ST.app.link.send(op));
      if (ack && ack.pin) ST.app.switchPin(ack.pin);
    });
  }

  ST.views.settings = {
    init() {
      ST.watchDirty(F());
      F().addEventListener('submit', async (e) => {
        e.preventDefault();
        const v = ST.collect(F());
        if (!v) return;
        const msg = checkBand(v);
        $('set-err').textContent = msg;
        if (msg) { $('t-fmax').classList.add('invalid'); return; }
        const ack = await ST.run($('set-save'), () => ST.app.link.send('settings', v));
        if (ack) delete F().dataset.dirty;
      });
      action($('a-pin'), 'Generate a new PIN? This page reconnects to it automatically; other open pages lose the device.', 'New PIN', 'new_pin');
      action($('a-wifi'), 'Forget the saved Wi-Fi? The ESP32 restarts into the SignalTest-Setup hotspot and this page loses it until you set it up again.', 'Forget Wi-Fi', 'wifi_reset');
      action($('a-reboot'), 'Restart the ESP32?', 'Restart', 'reboot');
      action($('a-defaults'), 'Restore ALL measurement settings to factory defaults (the zero offset must be measured again)?', 'Restore defaults', 'defaults');
      fillBroker();
      $('b-save').addEventListener('click', () => {
        const err = ST.broker.save($('b-url').value, $('b-user').value, $('b-pass').value);
        $('b-err').textContent = err;
        if (!err) ST.toast('Broker saved. It is used the next time you connect.', false);
      });
      $('b-reset').addEventListener('click', () => { ST.broker.reset(); fillBroker(); $('b-err').textContent = ''; ST.toast('Default broker restored', false); });
    },
    onStatus(st) {
      const s = st.settings || {};
      ST.fillForm(F(), s);
      const kv = $('dev-info');
      kv.textContent = '';
      [['PIN', st.pin], ['Firmware', st.fw], ['MAC', st.mac], ['IP address', st.ip], ['Wi-Fi signal', st.rssi + ' dBm'],
        ['Uptime', Math.floor(st.uptime / 60) + ' min'], ['Free heap', Math.round(st.heap / 1024) + ' kB']]
        .forEach((r) => { kv.appendChild(ST.el('span', r[0])); kv.appendChild(ST.el('b', String(r[1]))); });
    }
  };
})();
