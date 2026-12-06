// view_cal.js - the Calibrate tab: zero, gain trim, sensor / filter / motor constants.
(function () {
  'use strict';
  const ST = window.ST, $ = ST.$;
  const F = () => $('f-cal');

  // Derived values from whatever is typed in the form (live preview, same formulas as the firmware).
  function preview() {
    const g = (id) => ST.parseNum($(id).value);
    const sens = g('s-sens'), r1 = g('s-r1k'), r2 = g('s-r2k'), r3 = g('s-r3k'), c1 = g('s-c1nf'), pp = g('s-pp'), k = g('s-k');
    const ratio = r2 / (r1 + r2);
    const rp = (r1 * r2) / (r1 + r2);                              // divider source impedance seen by C1
    const fc = 1 / (2 * Math.PI * (rp + r3) * 1000 * c1 * 1e-9);
    $('d-ratio').textContent = ST.fmt(ratio, 4);
    $('d-mvpa').textContent = ST.fmt(sens * ratio, 2) + ' mV/A';
    $('d-fc').textContent = ST.fmt(fc, 0) + ' Hz';
    $('d-f1k').textContent = ST.fmt(k * pp / 60, 3) + ' Hz per rpm';
  }

  ST.views.cal = {
    init() {
      ST.watchDirty(F());
      F().addEventListener('input', preview);
      $('s-preset').addEventListener('change', () => {
        if ($('s-preset').value) { $('s-sens').value = $('s-preset').value; F().dataset.dirty = '1'; preview(); }
      });
      F().addEventListener('submit', async (e) => {
        e.preventDefault();
        const v = ST.collect(F());
        if (!v) return;
        const ack = await ST.run($('cal-save'), () => ST.app.link.send('settings', v));
        if (ack) delete F().dataset.dirty;
      });
      $('zero').addEventListener('click', async () => {
        if (!(await ST.ask('Is the motor power OFF (zero current through the sensor)?', 'Yes, measure zero'))) return;
        ST.run($('zero'), () => ST.app.link.send('zero'));
      });
      $('f-gain').addEventListener('submit', (e) => {
        e.preventDefault();
        const v = ST.collect($('f-gain'));
        if (v) ST.run($('gain'), () => ST.app.link.send('gain', { amps: v.amps }));
      });
    },
    onStatus(st) {
      const s = st.settings || {};
      ST.fillForm(F(), { sens: s.sens, r1k: s.r1k, r2k: s.r2k, r3k: s.r3k, c1nf: s.c1nf, pp: s.pp, k: s.k });
      $('c-zero').textContent = ST.fmt(s.zero, 1) + ' mV';
      $('c-gain').textContent = ST.fmt(s.gain, 4);
      preview();
    },
    onLive(lv) {
      $('c-mv').textContent = ST.fmt(lv.pin_mv, 1) + ' mV';
      $('c-raw').textContent = `${lv.raw_min} / ${lv.raw_max} / ${ST.fmt(lv.raw_mean, 0)}`;
      $('zero').disabled = !!lv.cal_busy;
    }
  };
})();
