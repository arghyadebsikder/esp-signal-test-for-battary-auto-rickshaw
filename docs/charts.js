// charts.js - small canvas plots (no library): spectrum, waveform, rpm scatter.
// Each function redraws from scratch and silently returns if the canvas is hidden (width 0).
(function () {
  'use strict';
  const ST = window.ST;

  // Size the canvas for the device pixel ratio and return a drawing context in CSS pixels.
  // IMPORTANT: the CSS height lives in data-h (never read it back from canvas.height or the height
  // attribute: assigning canvas.height rewrites that attribute, which made the canvas grow on every redraw
  // on high-density phone screens until the browser refused to draw it).
  const MAX_SIDE = 4096;
  function prep(cv) {
    const w = cv.clientWidth;
    if (!w) return null;
    if (!cv.dataset.h) cv.dataset.h = cv.getAttribute('height') || '200';
    const full = Number(cv.dataset.h) || 200, small = Number(cv.dataset.hs) || full;
    const h = w < 500 ? small : full;
    const dpr = Math.min(window.devicePixelRatio || 1, 3, MAX_SIDE / Math.max(w, h));
    const bw = Math.round(w * dpr), bh = Math.round(h * dpr);
    if (cv.width !== bw) cv.width = bw;
    if (cv.height !== bh) cv.height = bh;
    cv.style.height = h + 'px';
    const c = cv.getContext('2d');
    c.setTransform(dpr, 0, 0, dpr, 0, 0);
    c.clearRect(0, 0, w, h);
    c.font = '12px Roboto,"Segoe UI",Arial,sans-serif';
    return { c, w, h };
  }

  function niceStep(range, n) {
    const raw = range / n, p = Math.pow(10, Math.floor(Math.log10(raw))), f = raw / p;
    return (f < 1.5 ? 1 : f < 3.5 ? 2 : f < 7.5 ? 5 : 10) * p;
  }
  const dashed = (c, on) => c.setLineDash(on ? [5, 4] : []);

  // ctx: {spec:{df,n,db10}, set (settings), fc, live, tach, xmode:'lin'|'log'}
  function spectrum(cv, x) {
    const P = prep(cv);
    if (!P || !x.spec || !x.spec.db10 || !x.spec.db10.length) return;
    const { c, w: W, h: H } = P;
    const L = 46, R = 8, T = 10, B = 24, pw = W - L - R, ph = H - T - B;
    const spec = x.spec, set = x.set || {}, df = spec.df, n = spec.db10.length;
    const xmax = n * df, log = x.xmode === 'log', xmin = log ? 100 : 0;
    const fmin = set.fmin || 500, fmax = set.fmax || 8000;
    const X = (f) => (log
      ? L + (Math.log(Math.max(f, xmin)) - Math.log(xmin)) / (Math.log(xmax) - Math.log(xmin)) * pw
      : L + (f - xmin) / (xmax - xmin) * pw);
    let mx = -200;
    for (let i = 0; i < n; i++) { const f = (i + 0.5) * df; if (f >= xmin && spec.db10[i] > mx) mx = spec.db10[i]; }
    const ymax = Math.ceil((mx / 10 + 4) / 10) * 10, ymin = ymax - 80;
    const Y = (db) => T + (ymax - Math.max(ymin, Math.min(ymax, db))) / (ymax - ymin) * ph;

    c.fillStyle = 'rgba(88,166,255,0.10)';                                   // search band
    c.fillRect(X(fmin), T, Math.max(0, X(Math.min(fmax, xmax)) - X(fmin)), ph);
    c.strokeStyle = '#222a33'; c.fillStyle = '#9aa4b0'; c.lineWidth = 1; c.textAlign = 'right';
    for (let db = ymin; db <= ymax; db += 20) {
      c.beginPath(); c.moveTo(L, Y(db)); c.lineTo(W - R, Y(db)); c.stroke(); c.fillText(String(db), L - 5, Y(db) + 4);
    }
    c.textAlign = 'center';
    let ticks = [];
    if (log) ticks = [100, 200, 500, 1000, 2000, 5000, 10000, 20000];
    else { const ns = niceStep(xmax, 6); for (let t = 0; t <= xmax; t += ns) ticks.push(t); }
    ticks.filter((t) => t <= xmax).forEach((t) => {
      c.beginPath(); c.moveTo(X(t), T); c.lineTo(X(t), T + ph); c.stroke();
      c.fillText(t >= 1000 ? (t / 1000) + 'k' : String(t), X(t), H - 7);
    });
    if (x.fc > xmin && x.fc < xmax) {                                        // filter corner
      c.strokeStyle = '#7d8590'; dashed(c, 1); c.beginPath(); c.moveTo(X(x.fc), T); c.lineTo(X(x.fc), T + ph); c.stroke(); dashed(c, 0);
      c.fillStyle = '#9aa4b0'; c.textAlign = 'left'; c.fillText('fc', X(x.fc) + 3, T + 10); c.textAlign = 'center';
    }
    if (set.k && set.pp && x.tach > 0) {                                     // where the tach says the peak should be
      const fe = x.tach * set.k * set.pp / 60;
      if (fe > xmin && fe < xmax) {
        c.strokeStyle = '#e3b341'; dashed(c, 1); c.beginPath(); c.moveTo(X(fe), T); c.lineTo(X(fe), T + ph); c.stroke(); dashed(c, 0);
        c.fillStyle = '#e3b341'; c.textAlign = 'left'; c.fillText('tach ' + Math.round(fe) + ' Hz', Math.min(X(fe) + 4, W - 90), T + 24);
      }
    }
    const lv = x.live;
    if (lv && lv.found && isFinite(lv.floor_db)) {                           // noise floor over the band
      c.strokeStyle = '#3fb950'; c.beginPath(); c.moveTo(X(fmin), Y(lv.floor_db)); c.lineTo(X(Math.min(fmax, xmax)), Y(lv.floor_db)); c.stroke();
    }
    c.strokeStyle = '#58a6ff'; c.lineWidth = 1.5; c.beginPath();
    let started = false;
    for (let i = 0; i < n; i++) {
      const f = (i + 0.5) * df;
      if (f < xmin) continue;
      const px = X(f), py = Y(spec.db10[i] / 10);
      if (!started) { c.moveTo(px, py); started = true; } else c.lineTo(px, py);
    }
    c.stroke();
    if (lv && lv.found && lv.top && lv.top.length && lv.peak_hz > xmin && lv.peak_hz < xmax) {   // peak marker
      const px = X(lv.peak_hz), py = Y(lv.top[0].db), right = px > W - 110;
      c.fillStyle = '#ff9f43'; c.beginPath(); c.arc(px, py, 5, 0, 6.2832); c.fill();
      c.textAlign = right ? 'right' : 'left';
      c.fillText(Math.round(lv.peak_hz) + ' Hz', px + (right ? -9 : 9), Math.max(T + 12, py - 6));
    }
    c.strokeStyle = '#30363d'; c.strokeRect(L, T, pw, ph);
  }

  // wave: {dt_us, ma:[...]}
  function waveform(cv, wave) {
    const P = prep(cv);
    if (!P || !wave || !wave.ma || !wave.ma.length) return;
    const { c, w: W, h: H } = P;
    const L = 46, R = 8, T = 8, B = 22, pw = W - L - R, ph = H - T - B, d = wave.ma, n = d.length;
    let m = 10;
    for (let i = 0; i < n; i++) m = Math.max(m, Math.abs(d[i]));
    m = Math.ceil(m * 1.1 / 10) * 10;
    const Y = (v) => T + (m - v) / (2 * m) * ph;
    c.strokeStyle = '#222a33'; c.fillStyle = '#9aa4b0'; c.lineWidth = 1; c.textAlign = 'right';
    [m, 0, -m].forEach((v) => { c.beginPath(); c.moveTo(L, Y(v)); c.lineTo(W - R, Y(v)); c.stroke(); c.fillText(String(v), L - 5, Y(v) + 4); });
    const tms = n * wave.dt_us / 1000, ns = niceStep(tms, 5);
    c.textAlign = 'center';
    for (let t = 0; t <= tms; t += ns) {
      const x = L + t / tms * pw;
      c.beginPath(); c.moveTo(x, T); c.lineTo(x, T + ph); c.stroke();
      if (x < W - R - 14) c.fillText(+t.toFixed(2) + ' ms', x, H - 6);
    }
    c.strokeStyle = '#58a6ff'; c.lineWidth = 1.5; c.beginPath();
    for (let i = 0; i < n; i++) { const x = L + i / (n - 1) * pw; if (i) c.lineTo(x, Y(d[i])); else c.moveTo(x, Y(d[i])); }
    c.stroke(); c.strokeStyle = '#30363d'; c.strokeRect(L, T, pw, ph);
  }

  // rows: log rows; errlim: percent
  function scatter(cv, rows, errlim) {
    const P = prep(cv);
    if (!P) return;
    const { c, w: W, h: H } = P;
    const L = 52, R = 10, T = 10, B = 30, pw = W - L - R, ph = H - T - B;
    const pts = rows.filter((r) => r.tach > 0 && r.rpm > 0);
    let mx = 1000;
    pts.forEach((r) => { mx = Math.max(mx, r.tach, r.rpm); });
    mx = Math.ceil(mx * 1.08 / 500) * 500;
    const X = (v) => L + v / mx * pw, Y = (v) => T + (1 - v / mx) * ph, lim = (errlim || 3) / 100;
    c.fillStyle = 'rgba(63,185,80,0.12)';
    c.beginPath(); c.moveTo(X(0), Y(0)); c.lineTo(X(mx), Y(mx * (1 + lim))); c.lineTo(X(mx), Y(mx * (1 - lim))); c.closePath(); c.fill();
    c.strokeStyle = '#222a33'; c.fillStyle = '#9aa4b0'; c.lineWidth = 1; c.textAlign = 'right';
    const ns = niceStep(mx, 5);
    for (let v = 0; v <= mx; v += ns) {
      c.beginPath(); c.moveTo(L, Y(v)); c.lineTo(W - R, Y(v)); c.stroke(); c.fillText(String(v), L - 5, Y(v) + 4);
      c.beginPath(); c.moveTo(X(v), T); c.lineTo(X(v), T + ph); c.stroke();
    }
    c.textAlign = 'center';
    for (let v = 0; v <= mx; v += ns) c.fillText(String(v), X(v), H - 14);
    c.fillText('tach rpm (x)  /  FFT rpm (y)', L + pw / 2, H - 2);
    c.strokeStyle = '#7d8590'; dashed(c, 1); c.beginPath(); c.moveTo(X(0), Y(0)); c.lineTo(X(mx), Y(mx)); c.stroke(); dashed(c, 0);
    pts.forEach((r) => { c.fillStyle = r.pass ? '#3fb950' : '#f85149'; c.beginPath(); c.arc(X(r.tach), Y(r.rpm), 5, 0, 6.2832); c.fill(); });
    c.strokeStyle = '#30363d'; c.strokeRect(L, T, pw, ph);
    if (!pts.length) { c.fillStyle = '#9aa4b0'; c.textAlign = 'center'; c.fillText('no points with a tach value yet', L + pw / 2, T + ph / 2); }
  }

  ST.charts = { spectrum, waveform, scatter };
})();
