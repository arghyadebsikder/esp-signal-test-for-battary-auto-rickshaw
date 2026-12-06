// util.js - small helpers shared by all views. Everything hangs off the global `ST`
// (no modules, so index.html also works when opened straight from disk).
// Rule: never use alert/confirm/prompt; use ST.toast and ST.ask.
(function () {
  'use strict';
  const ST = (window.ST = window.ST || {});

  ST.$ = (id) => document.getElementById(id);

  ST.el = (tag, text, cls) => {
    const e = document.createElement(tag);
    if (text !== undefined) e.textContent = text;
    if (cls) e.className = cls;
    return e;
  };

  // Fixed decimals, '--' for missing / non-finite values.
  ST.fmt = (v, d) => (v === null || v === undefined || !isFinite(v) ? '--' : Number(v).toFixed(d));

  // Locale-tolerant number parser: accepts "3,5". NaN for empty or junk.
  ST.parseNum = (s) => {
    s = String(s === undefined || s === null ? '' : s).trim().replace(',', '.');
    if (s === '') return NaN;
    const n = Number(s);
    return isFinite(n) ? n : NaN;
  };

  let toastTimer = 0;
  ST.toast = (msg, isErr) => {
    const t = ST.$('toast');
    t.textContent = msg;
    t.className = isErr ? 'err' : '';
    t.style.display = 'block';
    clearTimeout(toastTimer);
    toastTimer = setTimeout(() => { t.style.display = 'none'; }, isErr ? 6000 : 3500);
  };

  // In-page replacement for confirm(). Resolves true / false.
  ST.ask = (text, okLabel) => new Promise((resolve) => {
    ST.$('m-text').textContent = text;
    ST.$('m-yes').textContent = okLabel || 'OK';
    const modal = ST.$('modal');
    modal.classList.add('on');
    ST.$('m-no').focus();
    const done = (v) => {
      modal.classList.remove('on');
      ST.$('m-yes').onclick = ST.$('m-no').onclick = null;
      resolve(v);
    };
    ST.$('m-yes').onclick = () => done(true);
    ST.$('m-no').onclick = () => done(false);
  });

  // Validate every [name] field of a form. Fields with data-min/data-max must be numbers in
  // range (data-int: whole numbers). Returns {name: value} or null (bad fields get .invalid).
  ST.collect = (form) => {
    const out = {};
    let bad = false;
    form.querySelectorAll('[name]').forEach((e) => {
      e.classList.remove('invalid');
      if (e.dataset.min !== undefined) {
        const n = ST.parseNum(e.value);
        const okRange = n >= Number(e.dataset.min) && n <= Number(e.dataset.max);
        if (!okRange || (e.dataset.int && Math.floor(n) !== n)) { e.classList.add('invalid'); bad = true; return; }
        out[e.name] = n;
      } else {
        const n = Number(e.value);
        out[e.name] = e.tagName === 'SELECT' && isFinite(n) ? n : e.value;
      }
    });
    if (bad) { ST.toast('Check the red fields', true); return null; }
    return out;
  };

  // Send a command while the button shows it is waiting. fn returns a promise (link.send).
  ST.run = async (btn, fn, okFallback) => {
    const label = btn ? btn.textContent : '';
    if (btn) { btn.disabled = true; btn.textContent = label.replace(/ \.\.\.$/, '') + ' ...'; }
    try {
      const ack = await fn();
      ST.toast((ack && ack.msg) || okFallback || 'done', false);
      return ack;
    } catch (e) {
      ST.toast(e.message || String(e), true);
      return null;
    } finally {
      if (btn) { btn.disabled = false; btn.textContent = label; }
    }
  };

  ST.download = (filename, text) => {
    const url = URL.createObjectURL(new Blob([text], { type: 'text/csv;charset=utf-8' }));
    const a = document.createElement('a');
    a.href = url; a.download = filename;
    document.body.appendChild(a); a.click(); a.remove();
    setTimeout(() => URL.revokeObjectURL(url), 2000);
  };

  ST.copyText = async (text) => {
    try {
      await navigator.clipboard.writeText(text);
      return true;
    } catch (e) {
      const ta = ST.$('csvbox');                 // fallback for http:// and old browsers
      ta.classList.remove('hide'); ta.value = text; ta.select();
      let ok = false;
      try { ok = document.execCommand('copy'); } catch (e2) { ok = false; }
      ta.classList.add('hide');
      return ok;
    }
  };

  // ---- broker preferences (localStorage; private mode may block it, so every access is guarded) ----
  ST.BROKER_DEFAULT = 'wss://broker.hivemq.com:8884/mqtt';
  ST.TOPIC_ROOT = 'rkbsig/v1';
  const store = {
    get(k, d) { try { const v = localStorage.getItem(k); return v === null ? d : v; } catch (e) { return d; } },
    set(k, v) { try { localStorage.setItem(k, v); } catch (e) { /* ignore */ } },
    del(k) { try { localStorage.removeItem(k); } catch (e) { /* ignore */ } }
  };
  ST.store = store;
  ST.broker = {
    get url() { return store.get('st_broker', ST.BROKER_DEFAULT); },
    get user() { return store.get('st_buser', ''); },
    get pass() { return store.get('st_bpass', ''); },
    // Returns an error string, or '' when saved.
    save(url, user, pass) {
      url = url.trim();
      if (!/^wss?:\/\/[^\s/]+(:\d+)?(\/\S*)?$/i.test(url)) return 'Use a WebSocket URL like wss://broker.hivemq.com:8884/mqtt';
      if (location.protocol === 'https:' && /^ws:\/\//i.test(url)) return 'This page is https, so the broker must be wss:// (browsers block ws://)';
      store.set('st_broker', url); store.set('st_buser', user || ''); store.set('st_bpass', pass || '');
      return '';
    },
    reset() { store.del('st_broker'); store.del('st_buser'); store.del('st_bpass'); }
  };
})();

// ---- forms that mirror device settings ----
// A form counts as "dirty" once the user typed in it; incoming status updates then no longer
// overwrite their input. ST.fillForm(form, values, true) forces the overwrite.
(function () {
  'use strict';
  const ST = window.ST;
  ST.watchDirty = (form) => form.addEventListener('input', () => { form.dataset.dirty = '1'; });
  ST.fillForm = (form, vals, force) => {
    if (form.dataset.dirty && !force) return;
    form.querySelectorAll('[name]').forEach((e) => {
      if (vals[e.name] !== undefined && document.activeElement !== e) e.value = String(vals[e.name]);
    });
    delete form.dataset.dirty;
  };
  ST.views = {};
})();
