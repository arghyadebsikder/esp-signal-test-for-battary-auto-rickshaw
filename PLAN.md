# SignalTest Online: ESP32 ripple monitor with an internet dashboard (plan v2)

_Planned by Claude Opus, 6 Dec 2026. Replaces the v1 "website on the ESP32" plan (kept as
PLAN-v1-local-AP.md; its sections 4–7 on signal chain, acquisition, DSP and recording still apply)._

## 1. What changes
- The dashboard is a **static website hosted on the internet** (GitHub Pages from `/docs` of this repo).
- The ESP32 joins the user's Wi-Fi, generates a **4-digit PIN**, and streams measurements.
  The user types the PIN on the website and monitors/controls that ESP32 in real time.
- Link: **MQTT** through a public broker (default HiveMQ public broker). No server or database.
  Broker host/ports are configurable on both sides so a private broker can replace it later.

## 2. Repository layout
```
PLAN.md  PLAN-v1-local-AP.md  README.md  CLAUDE.md  .gitignore
firmware/SignalTest/         Arduino sketch (folder name == .ino name)
  SignalTest.ino             setup()/loop() wiring only
  config.h                   pins, defaults, broker, topic prefix
  secrets_example.h          optional compile-time Wi-Fi (copy to secrets.h, git-ignored)
  settings.h/.cpp            Settings struct, NVS, validation, derived values, to/from JSON
  adc_sampler.h/.cpp         IDF adc_continuous burst capture + cali + fs estimate   (reuse v1)
  fft.h/.cpp, dsp.h/.cpp     FFT, current, peak, SNR, top peaks (no Arduino headers)  (reuse v1)
  measurement.h/.cpp         DSP task, Snapshot+mutex, averaging, hold, record, zero/gain cal (reuse v1)
  test_log.h/.cpp            LittleFS CSV log                                       (reuse v1)
  wifi_setup.h/.cpp          STA connect; fallback setup AP + captive portal to enter Wi-Fi
  pin_code.h/.cpp            4-digit PIN: generate, store in NVS, collision handling
  cloud_link.h/.cpp          MQTT client: status/live/cmd/ack/log topics, JSON encode, cmd dispatch
  json_util.h/.cpp           tiny helpers: escape, extract number/string field from flat JSON
docs/                        the website (GitHub Pages serves this folder)
  index.html  style.css  app.js  link.js (MQTT wrapper)  charts.js (canvas plots)
  vendor/mqtt.min.js         vendored mqtt.js browser build (no CDN at runtime)
tools/
  dsp_test.cpp               host g++ DSP test (reuse v1)
  fake_device.py             optional: publishes fake live data to the broker for a PIN (paho-mqtt if available)
```

## 3. Firmware
### 3.1 Wi-Fi
1. On boot load saved SSID/password from NVS (else from `secrets.h` if present).
2. Try STA for 20 s. On success print IP/RSSI.
3. If none saved or connect fails: start **setup AP** `SignalTest-Setup` (open), DNS answering all names,
   captive-portal probe routes → setup page (reuse v1 portal logic). Page shows the PIN, scans and lists
   networks, form for SSID/password → save to NVS → reboot. Keep retrying STA in background is not needed.
4. Long-press BOOT (GPIO0) ≥ 3 s at runtime, or `wifi_reset` command, clears saved Wi-Fi → setup AP.
5. Auto-reconnect on Wi-Fi loss (WiFi.setAutoReconnect + MQTT reconnect with backoff).

### 3.2 PIN
- 4 digits `1000–9999` from `esp_random()`, stored in NVS so it survives reboots (user does not need to
  re-enter it). Command `new_pin` regenerates.
- Collision check at MQTT connect: subscribe to own `status` topic; if a retained status with a different
  `mac` and `online:true` arrives within 2 s, generate a new PIN and repeat.
- Shown: Serial Monitor banner (115200 baud) at boot and every 15 s:
  `==== SignalTest PIN: 4821 ====  open https://<site>  (Wi-Fi OK, broker OK)`; on the setup page;
  onboard LED (GPIO2) blinks the PIN digits after boot (optional nicety, skip if complex).

### 3.3 MQTT
- Prefer the ESP-IDF `esp-mqtt` client bundled in Arduino-ESP32 3.x (`#include "mqtt_client.h"`): no
  third-party library, async, supports large messages. Verify it is available in the installed core;
  if not, fall back to PubSubClient (document Library Manager install).
- Default broker: `mqtt://broker.hivemq.com:1883` (plain TCP from ESP32). Client id `signaltest-<mac>`.
- Topic prefix `rkbsig/v1/<PIN>/`:
  | Topic | Dir | Retained | Content |
  |---|---|---|---|
  | `status` | dev→web | yes | `{online, mac, fw, ip, rssi, uptime, pin, settings{...}, derived{ratio, mv_per_a, fc_hz}}`; LWT `{online:false}` retained |
  | `live` | dev→web | no | ~3 Hz snapshot: seq, i_dc, i_rms, i_pp, pin_mv, raw_mean, peak_hz, rpm, snr_db, floor_db, top[5]{hz,db,rpm}, fs_set, fs_meas, capture_ms, fft_ms, heap, clip, warnings[], hold, rec{active,i,n}, spectrum{df, n, db10[] ≤256 max-hold decimated 0..fs/2}, wave{dt_us, ma[] ≤200} |
  | `cmd` | web→dev | no | `{id, op, ...}` ops: `settings` (fields), `zero`, `gain{amps}`, `hold{on}`, `record{throttle,tach,note}`, `log_get`, `log_undo`, `log_clear`, `new_pin`, `wifi_reset`, `reboot`, `defaults` |
  | `ack` | dev→web | no | `{id, op, ok, msg}` |
  | `log` | dev→web | no | `{rows:[...]}` full log on `log_get` and after each change; also `{row:{...}}` when a point finishes |
- Spectrum 256 ints + wave 200 ints keeps each live message ≈ 3–4 KB. Publish from loop() (not the DSP task)
  by copying the Snapshot; skip publish if previous not yet sent. Live publishing pauses when nobody is
  watching? Not required — always publish at configurable rate (default 3 Hz, 1–5).
- Settings changed via `cmd` are validated/clamped, saved to NVS, applied (DSP restart when fs/N change),
  then `status` is republished.

### 3.4 Serial
Also print one compact line per second (I, f, rpm, SNR) so the bench works even without the website.

## 4. Website (`docs/`)
- Vanilla JS, no build step, no CDN at runtime (mqtt.js vendored). Works on phone and laptop, dark theme,
  large touch targets. Connects over `wss://broker.hivemq.com:8884/mqtt` (HTTPS page requires WSS).
- **PIN screen:** 4 large digit boxes (numeric keypad), Connect button, remembers last PIN (localStorage),
  `?pin=1234` URL param auto-connects. On connect subscribe `status`; if retained status `online:true`
  arrives within 5 s → dashboard; if `online:false` → "Device 1234 is offline (last seen …)"; nothing →
  "No device with PIN 1234 found. Check the Serial Monitor PIN and that the ESP32 is on Wi-Fi."
- **Header:** PIN, device online dot, broker connection dot, data age ("updated 0.3 s ago", turns amber > 2 s,
  red > 5 s), RSSI, Disconnect/change PIN.
- **Tabs** (same content as v1 §9): Live (tiles, tach input with live % error + PASS/FAIL, spectrum with
  band shading / fc line / peak marker / expected-from-tach marker / floor line, waveform, top-peaks table,
  hold), Test log (record form with progress, table, scatter FFT rpm vs tach rpm with ±3 % band, CSV
  download + copy, undo, clear with in-page confirm), Calibrate (zero, gain trim, sensor preset, R1/R2/R3/C1
  with derived ratio/fc, pole pairs, k), Settings (fs, N, band, averaging, compensation, thresholds,
  captures/point, publish rate; device actions new PIN / Wi-Fi reset / reboot / defaults), Help.
- Every command shows pending → ok/error from `ack` (timeout 5 s → error toast). Never alert/confirm/prompt.
- Advanced: broker URL editable in Help/Settings (localStorage) to match a custom firmware broker.

## 5. Security note (document in README)
The public broker is open: anyone who knows/guesses a PIN (or subscribes to the wildcard) can see data
and send commands. Acceptable for bench tests only. Upgrade path: private broker (HiveMQ Cloud / EMQX
Serverless free tier) with username/password, set in `config.h` and the site's broker setting.

## 6. Verification
- `arduino-cli compile --fqbn esp32:esp32:esp32 firmware/SignalTest` clean on latest core 3.x.
- `tools/dsp_test.cpp` passes (v1 cases).
- Website: serve `docs/` locally, run a fake device (Python publishing to the public broker on a test PIN,
  or a `?demo=1` mode in app.js that generates fake live data without a broker) and check all tabs render
  on a 390 px-wide viewport and a laptop viewport.
