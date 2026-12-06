// link.js - MQTT link to one device (PIN), using the vendored mqtt.js browser build.
//
// Events (link.on(name, fn)):
//   conn    {state:'connecting'|'connected'|'reconnecting'|'closed', attempt, delay, error}
//   status  parsed retained status message      live  parsed live message
//   log     parsed log chunk                    ack   parsed ack (also resolves send())
//   nodevice  no status message arrived within 5 s of subscribing
// Reconnects with exponential backoff (1 s, 2 s, 4 s ... capped at 15 s, plus jitter).
// ST.DemoLink (demo.js) offers the same interface without a broker.
(function () {
  'use strict';
  const ST = window.ST;
  const NO_DEVICE_MS = 5000, ACK_TIMEOUT_MS = 5000, BACKOFF_MAX_MS = 15000;

  class Link {
    constructor() {
      this.h = {};
      this.client = null;
      this.pin = null;
      this.attempt = 0;
      this.pending = new Map();      // id -> {resolve, reject, timer}
      this.seq = 0;
      this.closing = true;
      this.state = 'closed';
      this.deviceOnline = null;      // null = unknown
      this.gotStatus = false;
    }

    on(name, fn) { (this.h[name] = this.h[name] || []).push(fn); return this; }
    emit(name, data) { (this.h[name] || []).forEach((fn) => { try { fn(data); } catch (e) { console.error(e); } }); }
    topic(name) { return `${ST.TOPIC_ROOT}/${this.pin}/${name}`; }
    get isOpen() { return this.state === 'connected'; }

    connect(pin) {
      this.disconnect();
      this.pin = String(pin);
      this.closing = false;
      this.attempt = 0;
      this.gotStatus = false;
      this.deviceOnline = null;
      this._open();
    }

    disconnect() {
      this.closing = true;
      clearTimeout(this.retryTimer);
      clearTimeout(this.noDevTimer);
      this._rejectAll('Disconnected');
      if (this.client) { try { this.client.end(true); } catch (e) { /* ignore */ } this.client = null; }
      this._setState('closed');
    }

    _setState(state, extra) {
      this.state = state;
      this.emit('conn', Object.assign({ state, attempt: this.attempt }, extra || {}));
    }

    _open() {
      if (this.closing) return;
      this._setState(this.attempt ? 'reconnecting' : 'connecting', { delay: 0 });
      if (typeof mqtt === 'undefined') { this._setState('closed', { error: 'mqtt.js did not load' }); return; }
      const opts = {
        clientId: 'stweb-' + Math.random().toString(16).slice(2, 10),
        clean: true, keepalive: 30, connectTimeout: 8000,
        reconnectPeriod: 0,                           // we do our own backoff below
        protocolVersion: 4
      };
      if (ST.broker.user) { opts.username = ST.broker.user; opts.password = ST.broker.pass; }
      let c;
      try { c = mqtt.connect(ST.broker.url, opts); } catch (e) { this._retry(e.message); return; }
      this.client = c;
      let lastError = '';
      c.on('connect', () => {
        if (c !== this.client) return;
        this.attempt = 0;
        ['status', 'live', 'ack', 'log'].forEach((t) => c.subscribe(this.topic(t), { qos: 0 }));
        this._setState('connected');
        if (!this.gotStatus) {
          clearTimeout(this.noDevTimer);
          this.noDevTimer = setTimeout(() => { if (!this.gotStatus && !this.closing) this.emit('nodevice'); }, NO_DEVICE_MS);
        }
      });
      c.on('message', (topic, payload) => { if (c === this.client) this._onMessage(topic, payload); });
      c.on('error', (e) => { lastError = (e && e.message) || String(e); });
      c.on('close', () => { if (c === this.client && !this.closing) this._retry(lastError); });
    }

    _retry(error) {
      if (this.closing) return;
      if (this.client) { try { this.client.end(true); } catch (e) { /* ignore */ } this.client = null; }
      this._rejectAll('Connection to the broker was lost');
      const delay = Math.min(BACKOFF_MAX_MS, 1000 * Math.pow(2, this.attempt)) + Math.random() * 400;
      this.attempt++;
      this._setState('reconnecting', { delay, error });
      clearTimeout(this.retryTimer);
      this.retryTimer = setTimeout(() => this._open(), delay);
    }

    _onMessage(topic, payload) {
      let msg;
      try { msg = JSON.parse(payload.toString()); } catch (e) { return; }      // ignore garbage
      if (!msg || typeof msg !== 'object') return;
      const name = topic.slice(topic.lastIndexOf('/') + 1);
      if (name === 'status') {
        this.gotStatus = true;
        this.deviceOnline = !!msg.online;
        this.emit('status', msg);
      } else if (name === 'live') this.emit('live', msg);
      else if (name === 'log') this.emit('log', msg);
      else if (name === 'ack') {
        const p = this.pending.get(msg.id);
        if (p) {
          clearTimeout(p.timer);
          this.pending.delete(msg.id);
          if (msg.ok) p.resolve(msg); else p.reject(new Error(msg.msg || 'command failed'));
        }
        this.emit('ack', msg);
      }
    }

    _rejectAll(why) {
      this.pending.forEach((p) => { clearTimeout(p.timer); p.reject(new Error(why)); });
      this.pending.clear();
    }

    // Send a command; resolves with the ack, rejects on error ack, timeout or lost link.
    send(op, params) {
      if (!this.isOpen) return Promise.reject(new Error('Not connected to the broker'));
      if (this.deviceOnline === false) return Promise.reject(new Error('The device is offline'));
      const id = 'c' + (++this.seq).toString(36) + Math.random().toString(36).slice(2, 5);
      const body = JSON.stringify(Object.assign({ id, op }, params || {}));
      return new Promise((resolve, reject) => {
        const timer = setTimeout(() => {
          this.pending.delete(id);
          reject(new Error('No reply from the device (timeout)'));
        }, ACK_TIMEOUT_MS);
        this.pending.set(id, { resolve, reject, timer });
        this.client.publish(this.topic('cmd'), body, { qos: 0 }, (err) => {
          if (err) { clearTimeout(timer); this.pending.delete(id); reject(new Error('Publish failed: ' + err.message)); }
        });
      });
    }
  }

  ST.Link = Link;
})();
