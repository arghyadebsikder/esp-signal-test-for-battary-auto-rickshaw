// demo.js - ST.DemoLink: a fake device with the same interface as ST.Link, used by ?demo=1.
// It produces plausible live data (6-step ripple at 0.7 Hz per rpm with harmonics, filter
// roll-off, noise floor), answers every command locally and keeps a small test log, so the
// whole UI can be tried without an ESP32 or a broker. The numbers are fake: never use them
// as measurements.
(function () {
  'use strict';
  const ST = window.ST;

  // name: [min, max, whole numbers only] - mirrors firmware settings_clamp().
  const RANGES = {
    sens: [5, 1000], r1k: [0.1, 1000], r2k: [0.1, 1000], r3k: [0.01, 1000], c1nf: [0.1, 100000],
    zero: [0, 3300], gain: [0.5, 2], pp: [1, 60, 1], k: [1, 24, 1], fmin: [50, 15000, 1], fmax: [100, 20000, 1],
    avg: [1, 10, 1], errlim: [0.1, 50], snrlim: [0, 60], caps: [1, 20, 1], rate: [1, 5, 1]
  };
  const DEFAULTS = () => ({
    sens: 100, r1k: 10, r2k: 20, r3k: 1, c1nf: 15, zero: 1650, gain: 1, pp: 7, k: 6, fs: 40000, n: 8192,
    fmin: 500, fmax: 8000, avg: 1, comp: 1, errlim: 3, snrlim: 10, caps: 5, rate: 3
  });
  const rnd = (a) => (Math.random() * 2 - 1) * a;

  class DemoLink {
    constructor() {
      this.h = {};
      this.state = 'closed';
      this.pin = '4821';
      this.s = DEFAULTS();
      this.t0 = performance.now();
      this.seq = 0;
      this.rec = { active: false, i: 0, n: 0, last_id: 0, last_pass: false, last_err: 0 };
      this.calBusy = false;
      this.hold = false;
      this.online = true;
      this.log = [];
      this.nextId = 1;
      // a few pre-recorded rows so the log tab has content
      [[20, 2210], [30, 3320], [40, 4350], [50, 5390], [60, 6430]].forEach(([thr, tach]) => this._addRow(thr, tach, tach * (1 + rnd(0.012)), 'demo data'));
    }

    on(name, fn) { (this.h[name] = this.h[name] || []).push(fn); return this; }
    emit(name, d) { (this.h[name] || []).forEach((fn) => fn(d)); }
    get isOpen() { return this.state === 'connected'; }

    connect(pin) {
      this.disconnect();
      this.pin = String(pin || this.pin);
      this.state = 'connecting';
      this.emit('conn', { state: 'connecting', attempt: 0 });
      this.timers = [setTimeout(() => {
        this.state = 'connected';
        this.emit('conn', { state: 'connected', attempt: 0 });
        this._status();
        this.emit('log', this._logMsg());
        this._startLive();
      }, 350)];
    }

    disconnect() {
      (this.timers || []).forEach(clearTimeout);
      clearInterval(this.liveTimer);
      this.timers = [];
      this.state = 'closed';
      this.emit('conn', { state: 'closed', attempt: 0 });
    }

    // ---- derived values, like the firmware ----
    _derived() {
      const s = this.s, ratio = s.r2k / (s.r1k + s.r2k), rp = (s.r1k * s.r2k) / (s.r1k + s.r2k);
      return { ratio, mv_per_a: s.sens * ratio, fc_hz: 1 / (2 * Math.PI * (rp + s.r3k) * 1000 * s.c1nf * 1e-9) };
    }
    _status() {
      this.emit('status', {
        online: this.online, mac: 'DEMO00000001', fw: 'demo', ip: '192.168.1.50', rssi: -58 + Math.round(rnd(3)),
        uptime: Math.round((performance.now() - this.t0) / 1000), pin: Number(this.pin), heap: 141000,
        settings: Object.assign({}, this.s), derived: this._derived()
      });
    }
    _logMsg() { return { total: this.log.length, start: 0, rows: this.log.slice() }; }

    _addRow(thr, tach, rpm, note) {
      const d = this._derived();
      const err = tach > 0 ? (rpm - tach) / tach * 100 : null;
      this.log.push({
        id: this.nextId++, up: Math.round((performance.now() - this.t0) / 1000) + 600, thr, tach: tach > 0 ? tach : null, rpm,
        std: 3 + Math.random() * 6, hz: rpm * 0.7, err, snr: 44 + rnd(3), idc: 1 + thr * 0.09, rms: 0.1 + thr * 0.002,
        pass: err !== null && Math.abs(err) < this.s.errlim, note: note || ''
      });
      void d;
      return this.log[this.log.length - 1];
    }

    // ---- live data ----
    _startLive() {
      clearInterval(this.liveTimer);
      const period = 1000 / this.s.rate;
      this.liveTimer = setInterval(() => this._live(), period);
    }

    _truth(t) { return 3000 + 260 * Math.sin(t / 7) + 40 * Math.sin(t * 1.3); }   // "true" rpm

    _live() {
      if (!this.online) return;
      const s = this.s, d = this._derived(), t = (performance.now() - this.t0) / 1000;
      const rpm = this._truth(t), f1 = rpm * s.k * s.pp / 60;
      if (!this.hold) this.seq++;
      const idc = 4.2 + 0.5 * Math.sin(t / 9) + rnd(0.02);
      const lines = [[f1, 0.26], [3 * f1, 0.09], [2 * f1, 0.035], [5 * f1, 0.02], [rpm / 60, 0.012]]
        .map(([f, a]) => ({ f: f + rnd(0.4), a: a * (1 + rnd(0.03)) }));
      const meas = (l) => l.a / Math.sqrt(1 + (l.f / d.fc_hz) * (l.f / d.fc_hz));            // raw spectrum amplitude
      const floorA = 0.0007;
      // spectrum 0 .. min(fs/2, 1.25 fmax)
      const fhi = Math.min(s.fs / 2, 1.25 * s.fmax), np = 256, df = fhi / np, db10 = [];
      for (let i = 0; i < np; i++) {
        const f = i * df + df / 2;
        let p = Math.pow(floorA * (1 + rnd(0.35)), 2) + Math.pow(0.02 * Math.exp(-f / 250), 2);
        lines.forEach((l) => {
          const dist = Math.abs(f - l.f) / df;
          if (dist < 0.75) p += Math.pow(meas(l), 2);
          else if (dist < 2.5) p += Math.pow(meas(l) * 0.04 / dist, 2);
        });
        db10.push(Math.max(-1200, Math.min(600, Math.round(100 * Math.log10(p)))));      // 10*20*log10(a) = 100*log10(a^2)
      }
      // waveform: 200 samples, 25 us apart, mA
      const dt = 1e6 / s.fs, wave = [];
      const ph = (t * 977) % (2 * Math.PI);
      for (let i = 0; i < 200; i++) {
        const tt = i * dt * 1e-6;
        let v = 0;
        lines.slice(0, 3).forEach((l) => { v += meas(l) * 1000 * Math.sin(2 * Math.PI * l.f * tt + ph + l.f); });
        wave.push(Math.round(v + rnd(7)));
      }
      const top = lines.slice(0, 4).sort((a, b) => b.a - a.a).map((l) => {
        const m = meas(l);
        return { hz: l.f, db: 20 * Math.log10(m), ma: l.a * 1000, rpm: l.f * 60 / (s.k * s.pp) };
      });
      const peak = top[0], floorDb = 20 * Math.log10(floorA);
      if (this.rec.active && !this.hold) {
        this.rec.i++;
        this.recAcc.push(peak.rpm);
        if (this.rec.i >= this.rec.n) this._finishRec();
      }
      const pinMv = s.zero + idc * d.mv_per_a;
      this.emit('live', {
        seq: this.seq, age_ms: Math.round(Math.random() * 60), up_ms: Math.round(performance.now() - this.t0),
        i_dc: idc, i_rms: 0.11 + rnd(0.005), i_pp: 0.52 + rnd(0.03), pin_mv: pinMv, raw_mean: pinMv * 4095 / 3100,
        raw_min: Math.round(pinMv * 4095 / 3100 - 30), raw_max: Math.round(pinMv * 4095 / 3100 + 30),
        found: true, peak_hz: peak.hz, rpm: peak.rpm, snr_db: peak.db - floorDb, floor_db: floorDb,
        top, fs_set: s.fs, fs_meas: s.fs * (1 + rnd(0.0004)), fft_n: s.n, capture_ms: 1000 * s.n / s.fs, fft_ms: 38,
        heap: 141000 + Math.round(rnd(800)), clip: 0, warnings: this.calBusy ? [] : [], hold: this.hold, cal_busy: this.calBusy,
        rec: Object.assign({}, this.rec),
        spectrum: { df, n: np, db10 }, wave: { dt_us: dt, ma: wave }
      });
    }

    _finishRec() {
      const r = this.recInfo, m = this.recAcc.reduce((a, b) => a + b, 0) / this.recAcc.length;
      const row = this._addRow(r.throttle, r.tach, m, r.note);
      this.rec.active = false;
      this.rec.last_id = row.id; this.rec.last_pass = row.pass; this.rec.last_err = row.err || 0;
      setTimeout(() => this.emit('log', this._logMsg()), 120);
    }

    // ---- commands ----
    send(op, p) {
      p = p || {};
      return new Promise((resolve, reject) => {
        if (!this.isOpen) { reject(new Error('Not connected to the broker')); return; }
        if (!this.online) { reject(new Error('The device is offline')); return; }
        setTimeout(() => {
          try { resolve(this._exec(op, p)); } catch (e) { reject(e); }
        }, 250 + Math.random() * 150);
      });
    }

    _exec(op, p) {
      const s = this.s, ok = (msg, extra) => Object.assign({ ok: true, op, msg }, extra || {});
      switch (op) {
        case 'settings': {
          const keys = Object.keys(p).filter((k) => k in s);
          if (!keys.length) throw new Error('no settings fields given');
          keys.forEach((k) => {
            let v = Number(p[k]);
            if (!isFinite(v)) throw new Error(`field '${k}' must be a number`);
            const r = RANGES[k];
            if (r) { v = Math.min(r[1], Math.max(r[0], v)); if (r[2]) v = Math.round(v); }
            if (k === 'fs') v = [20000, 40000, 50000, 80000].reduce((a, b) => (Math.abs(b - v) < Math.abs(a - v) ? b : a));
            if (k === 'n') v = [2048, 4096, 8192, 16384].reduce((a, b) => (Math.abs(b - v) < Math.abs(a - v) ? b : a));
            if (k === 'comp') v = v ? 1 : 0;
            s[k] = v;
          });
          this._status(); this._startLive();
          return ok('saved');
        }
        case 'zero':
          this.calBusy = true;
          setTimeout(() => { this.calBusy = false; s.zero = 1650 + 2.5 + rnd(0.3); this._status(); }, 2000);
          return ok('measuring zero, about 2 s');
        case 'gain': {
          const a = Number(p.amps);
          if (!(a >= 0.5 && a <= 100)) throw new Error('enter the known current, 0.5 to 100 A');
          s.gain = Math.min(2, Math.max(0.5, a / 4.2));
          this._status();
          return ok('gain trim saved');
        }
        case 'hold': this.hold = !!p.on; return ok(this.hold ? 'held' : 'released');
        case 'record': {
          const thr = Number(p.throttle), tach = p.tach === undefined ? 0 : Number(p.tach);
          if (!(thr >= 0 && thr <= 100)) throw new Error('throttle must be a number from 0 to 100 %');
          if (!(tach >= 0 && tach <= 100000)) throw new Error('tach rpm must be a number from 0 to 100000');
          if (this.rec.active) throw new Error('already recording');
          if (this.hold) throw new Error('release Hold first');
          this.recInfo = { throttle: thr, tach, note: String(p.note || '').slice(0, 60) };
          this.recAcc = [];
          this.rec = Object.assign(this.rec, { active: true, i: 0, n: s.caps });
          return ok('recording');
        }
        case 'log_get': setTimeout(() => this.emit('log', this._logMsg()), 100); return ok('log requested');
        case 'log_undo':
          if (!this.log.length) throw new Error('nothing to delete');
          this.log.pop(); setTimeout(() => this.emit('log', this._logMsg()), 100); return ok('last row deleted');
        case 'log_clear': this.log = []; setTimeout(() => this.emit('log', this._logMsg()), 100); return ok('log cleared');
        case 'defaults': this.s = DEFAULTS(); this._status(); this._startLive(); return ok('defaults restored (zero offset must be measured again)');
        case 'new_pin': {
          const pin = String(1000 + Math.floor(Math.random() * 9000));
          this.pin = pin;
          return ok('new PIN ' + pin, { pin: Number(pin) });
        }
        case 'wifi_reset':
        case 'reboot':
          this.online = false; this._status();
          setTimeout(() => { this.online = true; this._status(); }, 4000);
          return ok(op === 'reboot' ? 'restarting' : 'Wi-Fi forgotten, restarting into setup hotspot');
        default: throw new Error('unknown op');
      }
    }
  }

  ST.DemoLink = DemoLink;
})();
