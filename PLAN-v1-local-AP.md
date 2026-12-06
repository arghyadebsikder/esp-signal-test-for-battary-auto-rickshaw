# SignalTest: ESP32-hosted ripple measurement website (plan)

_Planned by Claude Opus, 6 Dec 2026. Implementation by Claude Sonnet follows this plan._

## 1. Goal
The ESP32 DevKit (38-pin, classic ESP32) on the bench rig makes its own Wi-Fi network and serves a
dashboard that measures everything the bench test needs, with no laptop and no internet:
DC current, ripple peak frequency, estimated rpm, SNR, spectrum, error vs laser tach, pass/fail,
calibration, and a test-matrix log with CSV export.

## 2. Platform and dependencies (keep flashing easy)
- **Arduino IDE 2 / arduino-cli, "esp32 by Espressif" core 3.x** (ESP-IDF 5.x underneath). Board: "ESP32 Dev Module".
- **Zero third-party libraries.** Only core libs: `WiFi`, `WebServer` (sync), `DNSServer`, `ESPmDNS`,
  `Preferences`, `LittleFS`, plus IDF headers `esp_adc/adc_continuous.h` and `esp_adc/adc_cali*.h`.
- No JSON library: responses built with `snprintf`/`String`; inputs arrive as form fields (`server.arg()`).
- The web UI is embedded in the firmware as raw string literals (no LittleFS upload step, no CDN:
  the AP has no internet). LittleFS (default partition's "spiffs" partition) holds only the test log.
- Partition scheme: default "Default 4MB with spiffs".

## 3. Network: fixed name, captive portal, fallbacks
- SoftAP: SSID `SignalTest-ESP32`, WPA2 password `signaltest` (both changeable in Settings, stored in NVS),
  channel 6, max 4 clients. AP IP **192.168.4.1** fixed via `softAPConfig(ip, ip, 255.255.255.0, …, dns=ip)`
  so DHCP hands out the ESP32 as DNS server. If the installed core has `WiFi.AP.enableDhcpCaptivePortal()`
  (DHCP option 114, core ≥ 3.1), call it too. Check the actual header signatures in the installed core.
- `DNSServer` on port 53 answers **every** name with 192.168.4.1, so `http://esp.signaltest` works
  (any name would). Hostname shown in UI is configurable (default `esp.signaltest`).
- mDNS bonus: `signaltest.local` (works on Windows/macOS/iOS; unreliable on Android).
- Captive-portal probe routes: `/generate_204`, `/gen_204` (Android), `/hotspot-detect.html`,
  `/library/test/success.html` (Apple), `/connecttest.txt`, `/ncsi.txt`, `/redirect` (Windows),
  `/canonical.html`, `/success.txt` (Firefox) → **302 to `http://esp.signaltest/`**.
  `onNotFound`: if Host is not our hostname or 192.168.4.1 → 302 to the portal; else 404.
- Known limits to document in README: browsers treat a bare unknown name as a search, so type
  `http://esp.signaltest` or `esp.signaltest/`; Android "Private DNS" bypasses the ESP DNS (use 192.168.4.1);
  Android may keep using mobile data on a Wi-Fi with no internet (tap "Stay connected" / turn off data);
  the captive mini-browser can't download files, so open the page in Chrome for CSV export.

## 4. Signal chain constants (all configurable, stored in NVS)
| Setting | Default | Use |
|---|---|---|
| ADC pin | GPIO34 (ADC1_CH6) | fixed in `config.h` |
| ACS712 sensitivity | 66 mV/A (30A); presets 185 (5A), 100 (20A), 40 (ACS758-50B) | current |
| R1, R2 | 10 kΩ, 20 kΩ | ratio = R2/(R1+R2) = 0.667 |
| R3, C1 | 1 kΩ, 15 nF | fc = 1/(2π·(R1‖R2 + R3)·C1) ≈ **1.38 kHz** (the divider's source impedance lowers it from the naive 10.6 kHz) |
| Zero offset | measured (pin mV at 0 A) | current |
| Gain trim | 1.000 | optional, from a known-current calibration |
| Pole pairs | 7 | rpm |
| Commutations per electrical cycle | 6 | rpm = f × 60 / (k × pole pairs) = f × 60 / 42 |
| Sample rate | 40 000 Hz (choices 20k/40k/50k/80k) | ADC continuous |
| FFT size | 8192 (choices 2048/4096/8192/16384 if heap allows) | |
| Search band | 500 – 8000 Hz | peak search |
| Spectral averaging | 1 (1–10 bursts) | lower noise floor |
| Filter amplitude compensation | on | divide amplitudes by first-order |H(f)| for reporting ripple amps; peak search uses the uncompensated spectrum |
| Pass limits | error < 3 %, SNR ≥ 10 dB | pass/fail |
| Captures per recorded point | 5 | test log |

The UI shows the derived ratio, effective mV/A at the pin, and fc live, so if the user changes the
filter parts (open issue: corner ~1.4 kHz) they only re-enter R/C values.

## 5. Acquisition (adc_sampler)
- IDF `adc_continuous` driver directly (not Arduino `analogContinuous`, which averages per frame).
  ADC1, `ADC_CONV_SINGLE_UNIT_1`, `ADC_DIGI_OUTPUT_FORMAT_TYPE1`, atten `ADC_ATTEN_DB_12`, 12-bit.
  Works alongside Wi-Fi because it is ADC1.
- Per burst: start, discard first ~256 samples, read until N samples collected, stop. Record `micros()`
  at each read return; estimate the real sample rate from samples/time between the first and last frames,
  smoothed with an EMA across bursts. Use the measured rate for frequency maths if within ±20 % of the
  setting (else use the setting and raise a warning flag). Show both in the UI.
- Convert raw → pin mV with `adc_cali` line-fitting (eFuse Vref). If cali unavailable, linear fallback.
- Count clipped samples (raw ≤ 5 or ≥ 4090) → "ADC clipping" warning.

## 6. DSP (fft + dsp), one FreeRTOS task pinned to core 1
1. DC: `mean_mV`. `I_dc = (mean_mV − zero_mV) / (sens × ratio) × gain`.
2. AC: subtract mean; RMS of AC part → ripple RMS current; also min/max → peak-to-peak current.
3. Hann window, in-place radix-2 float FFT (own ~60-line implementation, precomputed twiddles).
   Amplitude per bin in amps: `2·|X| / Σw` scaled by current conversion. Optional averaging of
   magnitude spectra over K bursts (power average).
4. Peak search in [fmin, fmax]: max bin, parabolic interpolation on dB magnitude for sub-bin frequency.
5. Noise floor: median amplitude in the band excluding ±5 bins around the peak.
   `SNR_dB = 20·log10(peak / floor)`.
6. Top-5 local maxima in band (≥ 3 bins apart) with frequency, dB, implied rpm. Shown in UI so the user
   can spot when the strongest line is a harmonic (e.g. 1× mechanical from prop imbalance, or 2×).
7. `rpm = f_peak × 60 / (k × pole_pairs)`.
8. Timings (capture ms, FFT ms) and free heap reported.
- Buffers allocated once (8192 → ~64 KB floats + raw), reallocated safely when N changes
  (task signalled to stop, realloc, restart). If malloc fails, fall back to the previous N and report it.
- Results go into a `Snapshot` struct guarded by a mutex; the web side only copies it.
- "Hold" flag freezes the snapshot.

## 7. Recording a test point (test_log)
- UI form: throttle %, tach rpm, note (e.g. "prop on", "1000 µF cap"). "Record" → POST `/api/record`.
- The measurement task collects the next M bursts (default 5) and stores mean ± std of FFT rpm,
  mean peak Hz, mean SNR, mean DC current, ripple RMS. Error % = (fft − tach)/tach × 100.
  Pass = |error| < limit AND SNR ≥ limit. Progress (i/M) shown in `/api/live`.
- Row appended to `/log.csv` on LittleFS (survives reboot, visible from any device). Columns:
  `id,uptime_s,throttle_pct,tach_rpm,fft_rpm,fft_rpm_std,peak_hz,error_pct,snr_db,i_dc_a,i_ripple_rms_a,pass,note`.
- Delete last row, clear all, download CSV.

## 8. HTTP API (web_api)
| Method | Path | Purpose |
|---|---|---|
| GET | `/`, `/app.js`, `/style.css` | UI (Cache-Control no-cache) |
| GET | `/api/live` | snapshot JSON: I_dc, ripple RMS/p-p, peak Hz, rpm, SNR, floor, top peaks, fs set/measured, timings, heap, clients, uptime, warnings, record progress, sequence number |
| GET | `/api/spectrum` | ≤ 512 points from 0 to fs/2, **max-hold decimated** so peaks survive; values dB re 1 A ×10 as ints; plus bin width |
| GET | `/api/wave` | first ~400 AC-coupled samples in mA (≈10 ms) for the waveform plot |
| GET | `/api/raw.csv` | full last burst: index, t_us, raw, pin_mV, amps (for Python analysis) |
| GET/POST | `/api/settings` | read all settings / save form fields (validated, clamped) |
| POST | `/api/settings/reset` | factory defaults |
| POST | `/api/cal/zero` | average ~2 s at 0 A, store zero_mV |
| POST | `/api/cal/gain` | form `amps=` known current → gain trim |
| POST | `/api/hold` | toggle freeze |
| POST | `/api/record` | start M-capture recording with throttle/tach/note |
| GET | `/api/log.csv` | CSV download |
| POST | `/api/log/undo`, `/api/log/clear` | edit log |
| POST | `/api/reboot` | restart (needed after Wi-Fi changes) |

## 9. Web UI (single page, vanilla JS, canvas charts, works on a phone)
- Top status bar: connection dot (turns red if polling fails), Wi-Fi clients, uptime, warnings
  (ADC clipping, sample-rate mismatch, low signal, no current).
- **Live tab** (default): big tiles: DC current (A), peak frequency (Hz), FFT rpm, SNR (dB, coloured
  vs threshold). Tach rpm input (large numeric keypad field) → live error % and PASS/FAIL badge.
  Spectrum chart (dB vs Hz, log or linear x toggle): shaded search band, dashed filter-fc line,
  peak marker with label, marker at expected peak from tach rpm, noise-floor line. Waveform chart.
  Top-peaks table. Hold button. Update rate ~3 Hz with in-flight guard (never overlapping fetches).
- **Test log tab**: record form (throttle %, tach rpm prefilled from Live, note), progress bar, table
  with pass/fail colouring, scatter plot FFT rpm vs tach rpm with y = x line and ±3 % band,
  Download CSV, Copy CSV, Undo, Clear (confirm in page, not `alert`).
- **Calibrate tab**: live pin mV and raw ADC; "Zero current" (instructions: switch off), known-current gain
  trim, sensor preset dropdown, R1/R2/R3/C1 with computed ratio and fc, pole pairs, k.
- **Settings tab**: sample rate, FFT size, band, averaging, compensation, thresholds, captures per point,
  Wi-Fi SSID/password/channel/hostname, reset defaults, reboot.
- **Help tab**: wiring summary, pass criteria, formulas, how to connect, troubleshooting.
- Dark, high-contrast, large touch targets; no external fonts or scripts.

## 10. File layout (small, focused files)
```
esp32-signaltest/
  PLAN.md  README.md (flashing + use)  CLAUDE.md (short code rules)
  firmware/SignalTest/
    SignalTest.ino        setup()/loop() wiring only
    config.h              pins, defaults, limits
    settings.h/.cpp       Settings struct, NVS load/save, validation, derived values
    adc_sampler.h/.cpp    adc_continuous + calibration, burst capture, fs estimate
    fft.h/.cpp            radix-2 FFT
    dsp.h/.cpp            current conversion, window, spectrum, peak/SNR/top peaks
    measurement.h/.cpp    DSP task, Snapshot + mutex, averaging, hold, recording, zero cal
    test_log.h/.cpp       LittleFS CSV log
    portal.h/.cpp         AP, DNS, mDNS, captive routes
    web_api.h/.cpp        JSON/CSV endpoints
    ui_html.h ui_js.h ui_css.h   embedded UI (raw string literals)
  tools/
    dsp_test.cpp          host g++ test: synthetic tone(s)+noise → checks peak/rpm/SNR
    mock_server.py        serves the UI with fake API data to preview on a laptop
```

## 11. Verification
- Compile with arduino-cli for `esp32:esp32:esp32` (core 3.x), zero warnings that matter.
- Host test: 2100 Hz + 3rd harmonic + PWM tone at 24 kHz + noise, fs 40 kHz, N 8192 → peak within
  ±1 Hz, rpm 3000 ± 3, SNR sensible; repeat at 4900 Hz and with the tone at 600 Hz.
- UI preview via mock server; check on a phone-sized viewport.
