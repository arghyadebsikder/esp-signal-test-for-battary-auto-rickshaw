// view_live.js - the Live tab: tiles, tach comparison, spectrum, waveform, strongest lines.
(function () {
  'use strict';
  const ST = window.ST, $ = ST.$;
  let xmode = (function () { try { return localStorage.getItem('st.xmode') === 'log' ? 'log' : 'lin'; } catch (e) { return 'lin'; } })();

  const tachVal = () => ST.parseNum($('tach').value);
  const set = () => (ST.app.status && ST.app.status.settings) || null;

  function tiles(lv) {
    const s = set(), has = lv && lv.found;
    $('v-idc').textContent = lv ? ST.fmt(lv.i_dc, 2) : '--';
    $('v-hz').textContent = has ? ST.fmt(lv.peak_hz, 1) : '--';
    $('v-rpm').textContent = has ? ST.fmt(lv.rpm, 0) : '--';
    $('v-snr').textContent = has ? ST.fmt(lv.snr_db, 1) : '--';
    const lim = s ? s.snrlim : 10;
    $('tile-snr').className = 'tile' + (!has ? '' : lv.snr_db >= lim ? ' good' : lv.snr_db >= lim - 6 ? ' mid' : ' bad');

    const tach = tachVal();
    $('tach').classList.toggle('invalid', $('tach').value.trim() !== '' && !(tach > 0));
    let err = null, pass = null;
    if (has && tach > 0 && s) {
      err = (lv.rpm - tach) / tach * 100;
      pass = Math.abs(err) < s.errlim && lv.snr_db >= s.snrlim;
    }
    $('v-err').textContent = err === null ? '--' : (err > 0 ? '+' : '') + ST.fmt(err, 2) + ' %';
    const b = $('badge');
    b.textContent = pass === null ? '--' : pass ? 'PASS' : 'FAIL';
    b.className = 'badge' + (pass === null ? '' : pass ? ' pass' : ' fail');
    $('hold').textContent = lv && lv.hold ? 'Resume' : 'Hold';
  }

  function peaks(lv) {
    const tb = $('peaks');
    tb.textContent = '';
    ((lv && lv.top) || []).forEach((p, i) => {
      const tr = ST.el('tr');
      [String(i + 1), ST.fmt(p.hz, 1), ST.fmt(p.db, 1), ST.fmt(p.ma, 1), ST.fmt(p.rpm, 0)].forEach((t) => tr.appendChild(ST.el('td', t)));
      tb.appendChild(tr);
    });
  }

  function diag(lv) {
    const kv = $('diag');
    kv.textContent = '';
    if (!lv) return;
    const binHz = lv.fs_meas && lv.fft_n ? lv.fs_meas / lv.fft_n : null;
    const rows = [
      ['Ripple RMS / p-p', ST.fmt(lv.i_rms * 1000, 0) + ' / ' + ST.fmt(lv.i_pp * 1000, 0) + ' mA'],
      ['Sample rate set / measured', ST.fmt(lv.fs_set, 0) + ' / ' + ST.fmt(lv.fs_meas, 0) + ' Hz'],
      ['FFT size / bin width', lv.fft_n + ' / ' + ST.fmt(binHz, 2) + ' Hz'],
      ['Capture / FFT time', ST.fmt(lv.capture_ms, 0) + ' / ' + ST.fmt(lv.fft_ms, 0) + ' ms'],
      ['Clipped samples', String(lv.clip)],
      ['Measurement age on device', ST.fmt(lv.age_ms, 0) + ' ms'],
      ['Free heap', Math.round(lv.heap / 1024) + ' kB']
    ];
    rows.forEach((r) => { kv.appendChild(ST.el('span', r[0])); kv.appendChild(ST.el('b', r[1])); });
  }

  function redraw() {
    const app = ST.app, lv = app.live, s = set();
    if (!lv) return;
    ST.charts.spectrum($('cv-spec'), {
      spec: lv.spectrum, set: s, fc: app.status && app.status.derived ? app.status.derived.fc_hz : 0,
      live: lv, tach: tachVal(), xmode
    });
    ST.charts.waveform($('cv-wave'), lv.wave);
  }

  ST.views.live = {
    init() {
      $('seg-x').querySelectorAll('button').forEach((x) => x.classList.toggle('on', x.dataset.v === xmode));
      $('tach').addEventListener('input', () => { tiles(ST.app.live); redraw(); });
      $('seg-x').addEventListener('click', (e) => {
        const b = e.target.closest('button');
        if (!b) return;
        xmode = b.dataset.v;
        try { localStorage.setItem('st.xmode', xmode); } catch (e) { /* ignore */ }
        $('seg-x').querySelectorAll('button').forEach((x) => x.classList.toggle('on', x === b));
        redraw();
      });
      $('hold').addEventListener('click', () => {
        const lv = ST.app.live;
        ST.run($('hold'), () => ST.app.link.send('hold', { on: !(lv && lv.hold) }));
      });
    },
    onStatus() { tiles(ST.app.live); redraw(); },
    onLive(lv) {
      tiles(lv); peaks(lv); diag(lv);
      if (!document.hidden && ST.app.tab === 'live') redraw();
    },
    show() { redraw(); },
    redraw
  };
})();
