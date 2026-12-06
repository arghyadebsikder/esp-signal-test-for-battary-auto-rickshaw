// view_log.js - the Test log tab: record form, table, CSV export, scatter plot.
(function () {
  'use strict';
  const ST = window.ST, $ = ST.$;
  const HEADER = 'id,uptime_s,throttle_pct,tach_rpm,fft_rpm,fft_rpm_std,peak_hz,error_pct,snr_db,i_dc_a,i_ripple_rms_a,pass,note';
  let wasActive = false, lastRecId = null;

  // Same columns / precision as the CSV the firmware stores.
  function toCsv(rows) {
    const q = (s) => '"' + String(s || '').replace(/"/g, '""') + '"';
    const f = (v, d) => (v === null || v === undefined ? '' : Number(v).toFixed(d));
    return HEADER + '\n' + rows.map((r) => [
      r.id, r.up, f(r.thr, 1), f(r.tach, 1), f(r.rpm, 1), f(r.std, 1), f(r.hz, 1), f(r.err, 2), f(r.snr, 1),
      f(r.idc, 3), f(r.rms, 4), r.pass ? 1 : 0, q(r.note)
    ].join(',')).join('\n') + '\n';
  }

  function renderTable() {
    const rows = ST.app.log, tb = $('logbody');
    tb.textContent = '';
    rows.forEach((r) => {
      const tr = ST.el('tr', undefined, r.tach === null ? '' : r.pass ? 'pass' : 'fail');
      const cells = [r.id, r.up, ST.fmt(r.thr, 0), ST.fmt(r.tach, 0), ST.fmt(r.rpm, 0), ST.fmt(r.std, 1), ST.fmt(r.hz, 1),
        r.err === null ? '--' : (r.err > 0 ? '+' : '') + ST.fmt(r.err, 2), ST.fmt(r.snr, 1), ST.fmt(r.idc, 2), ST.fmt(r.rms, 3),
        r.tach === null ? '--' : r.pass ? 'PASS' : 'FAIL', r.note];
      cells.forEach((v, i) => { const td = ST.el('td', String(v)); if (i === 11) td.className = 'pf'; tr.appendChild(td); });
      tb.appendChild(tr);
    });
    $('log-empty').hidden = rows.length > 0;
    const online = ST.app.link.isOpen;
    ['undo', 'clear', 'dl', 'copy'].forEach((id) => { $(id).disabled = !rows.length || (!online && (id === 'undo' || id === 'clear')); });
    drawScatter();
  }

  function drawScatter() {
    const s = ST.app.status && ST.app.status.settings;
    ST.charts.scatter($('cv-sc'), ST.app.log, s ? s.errlim : 3);
  }

  function updateRec(lv) {
    const r = lv ? lv.rec : null, on = !!(r && r.active);
    $('rec').disabled = on || !!(lv && lv.hold) || !ST.app.link.isOpen;
    $('rec-bar').style.width = on && r.n ? Math.round(r.i / r.n * 100) + '%' : '0';
    $('rec-msg').textContent = on ? `capturing ${r.i} / ${r.n}` : lv && lv.hold ? 'release Hold to record' : '';
    if (r) {
      if (lastRecId === null) lastRecId = r.last_id;
      if (wasActive && !on && r.last_id !== lastRecId) {
        ST.toast(`Row ${r.last_id} saved: ${r.last_pass ? 'PASS' : 'FAIL'} (${r.last_err > 0 ? '+' : ''}${ST.fmt(r.last_err, 2)} %)`, false);
      }
      lastRecId = r.last_id;
      wasActive = on;
    }
  }

  function submitRecord(e) {
    e.preventDefault();
    const thr = ST.parseNum($('r-thr').value), tachTxt = $('r-tach').value.trim(), tach = ST.parseNum(tachTxt);
    let bad = false;
    $('r-thr').classList.toggle('invalid', !(thr >= 0 && thr <= 100));
    if (!(thr >= 0 && thr <= 100)) bad = true;
    const tachBad = tachTxt !== '' && !(tach >= 0 && tach <= 100000);
    $('r-tach').classList.toggle('invalid', tachBad);
    if (tachBad) bad = true;
    if (bad) { ST.toast('Throttle must be 0-100 %, tach 0-100000 rpm', true); return; }
    const p = { throttle: thr, note: $('r-note').value.trim().slice(0, 60) };
    if (tachTxt !== '') p.tach = tach;
    ST.run($('rec'), () => ST.app.link.send('record', p), 'recording');
  }

  ST.views.log = {
    init() {
      $('f-rec').addEventListener('submit', submitRecord);
      $('dl').addEventListener('click', () => ST.download('signaltest_log.csv', toCsv(ST.app.log)));
      $('copy').addEventListener('click', async () => {
        ST.toast((await ST.copyText(toCsv(ST.app.log))) ? 'CSV copied' : 'Copy failed: use Download CSV', false);
      });
      $('undo').addEventListener('click', () => ST.run($('undo'), () => ST.app.link.send('log_undo')));
      $('clear').addEventListener('click', async () => {
        if (await ST.ask('Delete ALL rows of the test log on the device? This cannot be undone.', 'Delete all')) {
          ST.run($('clear'), () => ST.app.link.send('log_clear'));
        }
      });
    },
    onLog() { renderTable(); },
    onLive(lv) { updateRec(lv); },
    onStatus() { drawScatter(); },
    show() {
      if ($('r-tach').value === '' && ST.parseNum($('tach').value) > 0) $('r-tach').value = $('tach').value;   // prefill from Live
      renderTable(); updateRec(ST.app.live);
    },
    onConn() { updateRec(ST.app.live); }
  };
})();
