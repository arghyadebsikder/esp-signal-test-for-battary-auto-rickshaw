// measurement.cpp - the acquisition/DSP loop (FreeRTOS task on core 1).
//
// Loop: capture a burst -> convert to mV -> time stats + FFT -> accumulate the
// power spectrum over `avg` bursts -> find peaks -> publish under the mutex.
// A short vTaskDelay after every burst lets the web server (loop task, same core)
// run; the capture itself blocks in the driver and costs no CPU.
#include "measurement.h"
#include "adc_sampler.h"
#include "config.h"
#include "fft.h"
#include "settings.h"
#include "test_log.h"
#include <Arduino.h>
#include "esp_heap_caps.h"
#include <math.h>
#include <string.h>

static SemaphoreHandle_t s_mtx;        // guards s_snap and s_traces
static Snapshot s_snap;
static Traces   s_traces;

// Working buffers (task only) and published copies.
// RAM budget (classic ESP32, shared with Wi-Fi + MQTT): per FFT size n we need
// re (4n) + im (4n) + cosine table (2n) bytes = 10n; plus 2n for s_acc only when averaging.
// The raw ADC codes are captured straight into the im buffer (it is free until the FFT),
// so there is no separate raw buffer. n = 8192 costs ~80 KB, n = 4096 ~40 KB.
static float*    s_re = nullptr;       // n floats: samples -> spectrum
static float*    s_im = nullptr;       // n floats: raw codes during capture, then FFT scratch
static float*    s_acc = nullptr;      // n/2 floats: power accumulator (only when avg > 1)
static uint16_t  s_wraw[WAVE_POINTS];  // first raw codes of the burst, for the waveform trace
static int       s_n = 0;              // active FFT size
static int       s_nTried = 0;         // last requested size we tried (avoid re-allocating every burst)
static uint32_t  s_adcFs = 0;          // sample rate the ADC is configured for

static volatile bool s_hold = false;
static volatile bool s_zeroReq = false;

// Recording state (written by web via meas_record_start, advanced by the task).
struct Rec {
  bool on; int m, i; float throttle, tach; char note[64];
  double rpmMean, rpmM2, hz, snr, idc, rms;
  bool skipFirst;     // the first result after Record may contain bursts from before the click
};
static Rec s_rec;

static void free_acc() { free(s_acc); s_acc = nullptr; }

static void free_buffers() {
  free(s_re); free(s_im); free_acc();
  s_re = s_im = nullptr;
  fft_free();
  s_n = 0;
}

// True if n-point buffers fit and still leave HEAP_RESERVE for Wi-Fi, lwIP and MQTT.
static bool heap_ok(int n) {
  const size_t need = (size_t)n * 10;
  const size_t freeB = heap_caps_get_free_size(MALLOC_CAP_8BIT);
  const size_t block = heap_caps_get_largest_free_block(MALLOC_CAP_8BIT);
  return freeB >= need + HEAP_RESERVE && block >= (size_t)n * sizeof(float);
}

static bool alloc_buffers(int n) {
  free_buffers();
  if (!heap_ok(n)) return false;
  if (!fft_init(n)) return false;
  s_re = (float*)malloc(n * sizeof(float));
  s_im = (float*)malloc(n * sizeof(float));
  if (!s_re || !s_im) { free_buffers(); return false; }
  s_n = n;
  return true;
}

// Power accumulator for spectral averaging, allocated only when avg > 1.
static bool ensure_acc() {
  if (s_acc) return true;
  if (heap_caps_get_free_size(MALLOC_CAP_8BIT) < (size_t)s_n * 2 + HEAP_RESERVE) return false;
  s_acc = (float*)malloc(s_n / 2 * sizeof(float));
  return s_acc != nullptr;
}

// Switch to FFT size n (called only when the requested size changes). Tries n, then
// smaller sizes down to MIN_FFT_N, and keeps the previous size if nothing fits.
static void change_fft_size(int n) {
  const int prev = s_n;
  xSemaphoreTake(s_mtx, portMAX_DELAY);
  bool ok = false;
  for (int t = n; t >= MIN_FFT_N && !ok; t /= 2) ok = alloc_buffers(t);
  if (!ok && prev > 0) ok = alloc_buffers(prev);
  s_snap.valid = false;                       // old spectrum no longer matches
  s_snap.fft_n = s_n;
  xSemaphoreGive(s_mtx);
  Serial.printf("measurement: FFT size %d (wanted %d), free heap %u bytes\n", s_n, n,
                (unsigned)heap_caps_get_free_size(MALLOC_CAP_8BIT));
  if (!ok) Serial.println("measurement: out of memory for FFT buffers");
}

static void set_hold_flag(bool h) {
  s_hold = h;
  xSemaphoreTake(s_mtx, portMAX_DELAY);
  s_snap.hold = h;
  xSemaphoreGive(s_mtx);
}

// ---- Traces for the website ---------------------------------------------------------
// Spectrum: dB re 1 A (x10) over 0 .. min(fs/2, 1.25*fmax), max-hold decimated to at
// most SPEC_POINTS so narrow peaks survive. Waveform: the first WAVE_POINTS samples of
// the burst, AC-coupled, in mA.
static void build_traces(Traces& tr, const float* spec, const uint16_t* raw, int n, int rawN,
                         float fs, const Settings& st, float a_per_mv, float mean_mv) {
  const float binHz = fs / n;
  float fhi = 1.25f * st.fmax;
  if (fhi > fs / 2) fhi = fs / 2;
  int binsHi = (int)(fhi / binHz);
  if (binsHi > n / 2) binsHi = n / 2;
  const int step = (binsHi + SPEC_POINTS - 1) / SPEC_POINTS > 0 ? (binsHi + SPEC_POINTS - 1) / SPEC_POINTS : 1;
  const int pts = binsHi / step;
  for (int p = 0; p < pts; p++) {
    float mx = 0;
    for (int j = 0; j < step; j++) { float v = spec[p * step + j]; if (v > mx) mx = v; }
    int v = (int)lroundf(20.0f * log10f(mx > 1e-6f ? mx : 1e-6f) * 10.0f);
    tr.spec[p] = (int16_t)(v < -1200 ? -1200 : (v > 600 ? 600 : v));
  }
  tr.spec_n = pts;
  tr.spec_df = step * binHz;
  const int wn = rawN < WAVE_POINTS ? rawN : WAVE_POINTS;
  for (int i = 0; i < wn; i++) {
    float ma = ((float)adc_raw_to_mv(raw[i]) - mean_mv) * a_per_mv * 1000.0f;
    tr.wave[i] = (int16_t)(ma < -32000 ? -32000 : (ma > 32000 ? 32000 : ma));
  }
  tr.wave_n = wn;
  tr.wave_dt_us = 1e6f / fs;
}

// ---- Recording ----------------------------------------------------------------
static void rec_finish(const Settings& st) {
  const double rpm = s_rec.rpmMean;
  const double sd = s_rec.m > 1 ? sqrt(s_rec.rpmM2 / (s_rec.m - 1)) : 0.0;
  LogRow row;
  memset(&row, 0, sizeof(row));
  row.uptime_s = millis() / 1000;
  row.throttle = s_rec.throttle; row.tach = s_rec.tach;
  row.fft_rpm = (float)rpm; row.rpm_std = (float)sd;
  row.peak_hz = (float)s_rec.hz; row.snr = (float)s_rec.snr;
  row.idc = (float)s_rec.idc; row.rms = (float)s_rec.rms;
  row.has_err = s_rec.tach > 0;
  row.err_pct = row.has_err ? (float)((rpm - s_rec.tach) / s_rec.tach * 100.0) : 0.0f;
  row.pass = row.has_err && fabsf(row.err_pct) < st.err_limit && row.snr >= st.snr_limit;
  strncpy(row.note, s_rec.note, sizeof(row.note) - 1);
  uint32_t id = test_log_append(row);
  xSemaphoreTake(s_mtx, portMAX_DELAY);
  s_snap.rec_on = false;
  s_snap.rec_last_id = id;                    // 0 if the write failed
  s_snap.rec_last_pass = row.pass;
  s_snap.rec_last_err = row.err_pct;
  xSemaphoreGive(s_mtx);
  s_rec.on = false;
}

static void rec_feed(const Snapshot& sn, const Settings& st) {
  if (!s_rec.on) return;
  if (s_rec.skipFirst) { s_rec.skipFirst = false; return; }
  if (!sn.pk_found) return;                   // empty result: wait for a usable one
  s_rec.i++;
  const double x = sn.rpm, d = x - s_rec.rpmMean;           // Welford running mean/variance
  s_rec.rpmMean += d / s_rec.i;
  s_rec.rpmM2 += d * (x - s_rec.rpmMean);
  s_rec.hz += (sn.pk_hz - s_rec.hz) / s_rec.i;
  s_rec.snr += (sn.snr_db - s_rec.snr) / s_rec.i;
  s_rec.idc += (sn.i_dc - s_rec.idc) / s_rec.i;
  s_rec.rms += (sn.rms - s_rec.rms) / s_rec.i;
  xSemaphoreTake(s_mtx, portMAX_DELAY);
  s_snap.rec_i = s_rec.i;
  xSemaphoreGive(s_mtx);
  if (s_rec.i >= s_rec.m) rec_finish(st);
}

// ---- Zero calibration -----------------------------------------------------------
static void do_zero_cal(const Settings& st) {
  xSemaphoreTake(s_mtx, portMAX_DELAY);
  s_snap.cal_busy = true;
  xSemaphoreGive(s_mtx);
  double sum = 0; int cnt = 0;
  const uint32_t t0 = millis();
  BurstInfo bi;
  int fails = 0;
  while ((millis() - t0 < 2000 || cnt < 3) && fails < 10) {
    uint16_t* raw = (uint16_t*)s_im;                 // im is free until the FFT (4n bytes >= 2n needed)
    if (!adc_sampler_capture(raw, s_n, bi)) { fails++; vTaskDelay(pdMS_TO_TICKS(20)); continue; }
    double s = 0;
    for (int i = 0; i < s_n; i++) s += adc_raw_to_mv(raw[i]);
    sum += s / s_n; cnt++;
    vTaskDelay(1);
  }
  if (cnt > 0) {
    Settings cur; settings_get(cur);
    cur.zero_mv = (float)(sum / cnt);
    settings_set(cur);
  }
  xSemaphoreTake(s_mtx, portMAX_DELAY);
  s_snap.cal_busy = false;
  xSemaphoreGive(s_mtx);
  s_zeroReq = false;
}

// ---- Main loop --------------------------------------------------------------------
static void task(void*) {
  float emaFs = 0;
  int avgCount = 0, avgSetting = 0;
  double sumIdc = 0, sumRms = 0, sumPp = 0, sumMv = 0;
  uint32_t clipAcc = 0, fftUsAcc = 0, capUsAcc = 0;
  uint16_t rmin = 4095, rmax = 0;
  float rmean = 0;
  bool wantAllocWarn = false;

  for (;;) {
    Settings st; settings_get(st);

    // Apply configuration changes.
    if ((int)st.fft_n != s_nTried || s_n == 0) {
      const int want = st.fft_n;
      s_nTried = want;
      change_fft_size(want);
      wantAllocWarn = (s_n != want);
      avgCount = 0;
      free_acc();
      if (s_n == 0) { vTaskDelay(pdMS_TO_TICKS(2000)); continue; }
    }
    if (st.fs != s_adcFs || !adc_sampler_ready()) {
      bool ok = adc_sampler_init(st.fs);
      xSemaphoreTake(s_mtx, portMAX_DELAY);
      if (ok) { s_adcFs = st.fs; s_snap.warn &= ~W_ADC; } else s_snap.warn |= W_ADC;
      xSemaphoreGive(s_mtx);
      emaFs = 0; avgCount = 0;
      if (!ok) { vTaskDelay(pdMS_TO_TICKS(1000)); continue; }
    }
    if (st.avg != avgSetting) {
      avgSetting = st.avg; avgCount = 0;
      if (avgSetting <= 1) free_acc();
    }
    // Averaging needs the accumulator; if RAM is short, fall back to no averaging.
    const int avgUse = (avgSetting > 1 && ensure_acc()) ? avgSetting : 1;

    if (s_zeroReq) { do_zero_cal(st); avgCount = 0; continue; }
    if (s_hold) { vTaskDelay(pdMS_TO_TICKS(100)); continue; }

    // 1. Capture.
    BurstInfo bi;
    uint16_t* raw = (uint16_t*)s_im;                 // im is free until the FFT (4n bytes >= 2n needed)
    if (!adc_sampler_capture(raw, s_n, bi)) {
      xSemaphoreTake(s_mtx, portMAX_DELAY);
      s_snap.warn |= W_ADC;
      xSemaphoreGive(s_mtx);
      vTaskDelay(pdMS_TO_TICKS(50));
      continue;
    }
    // 2. Sample rate: smooth the measured value across bursts.
    if (bi.fs_meas > 0) emaFs = emaFs == 0 ? bi.fs_meas : 0.8f * emaFs + 0.2f * bi.fs_meas;
    const bool useMeas = emaFs > 0 && fabsf(emaFs / st.fs - 1.0f) < 0.20f;
    const float fsUse = useMeas ? emaFs : (float)st.fs;

    // 3. Convert, analyse.
    const int wcopy = s_n < WAVE_POINTS ? s_n : WAVE_POINTS;
    memcpy(s_wraw, raw, wcopy * sizeof(uint16_t));   // keep the start for the waveform trace
    for (int i = 0; i < s_n; i++) s_re[i] = (float)adc_raw_to_mv(raw[i]);   // raw is consumed here
    DspCfg c;
    c.fs = fsUse; c.n = s_n; c.fmin = st.fmin; c.fmax = st.fmax;
    c.a_per_mv = settings_a_per_mv(st); c.zero_mv = st.zero_mv; c.fc = settings_fc(st);
    c.comp = st.comp; c.pole_pairs = st.pole_pairs; c.comm_k = st.comm_k;
    DspTime tm;
    const uint32_t tf = micros();
    dsp_time_and_spectrum(s_re, s_im, c, tm);
    const uint32_t fftUs = micros() - tf;

    // 4. Average the power spectrum over `avg` bursts.
    const int half = s_n / 2;
    if (avgCount == 0) {
      if (avgUse > 1) for (int k = 0; k < half; k++) s_acc[k] = s_re[k] * s_re[k];
      sumIdc = sumRms = sumPp = sumMv = 0; clipAcc = 0; rmin = 4095; rmax = 0; rmean = 0;
      fftUsAcc = capUsAcc = 0;
    } else if (avgUse > 1) {
      for (int k = 0; k < half; k++) s_acc[k] += s_re[k] * s_re[k];
    }
    avgCount++;
    fftUsAcc += fftUs;
    capUsAcc += (uint32_t)(bi.cap_ms * 1000);
    sumIdc += tm.i_dc; sumRms += tm.rms; sumPp += tm.pp; sumMv += tm.mean_mv;
    clipAcc += bi.clipped;
    if (bi.raw_min < rmin) rmin = bi.raw_min;
    if (bi.raw_max > rmax) rmax = bi.raw_max;
    rmean += bi.raw_mean;
    vTaskDelay(1);                                   // let the web server breathe

    if (avgCount < avgUse) continue;

    // 5. Publish.
    const float invK = 1.0f / avgCount;
    if (avgUse > 1) for (int k = 0; k < half; k++) s_re[k] = sqrtf(s_acc[k] * invK);
    DspPeaks pk;
    const uint32_t tp = micros();
    dsp_find_peaks(s_re, s_im, c, pk);
    fftUsAcc += micros() - tp;

    // Build the small traces outside the lock, copy them in below.
    Traces tr;
    build_traces(tr, s_re, s_wraw, s_n, wcopy, fsUse, st, c.a_per_mv, tm.mean_mv);

    xSemaphoreTake(s_mtx, portMAX_DELAY);
    s_traces = tr;
    Snapshot& sn = s_snap;
    uint32_t warn = 0;                               // recomputed each time (a successful capture also clears W_ADC)
    sn.valid = true;
    sn.seq++;
    sn.t_ms = millis();
    sn.mean_mv = (float)(sumMv * invK);
    sn.i_dc = (float)(sumIdc * invK);
    sn.rms = (float)(sumRms * invK);
    sn.pp = (float)(sumPp * invK);
    sn.pk_found = pk.found;
    sn.pk_hz = pk.hz; sn.pk_amp = pk.amp; sn.floor_amp = pk.floor_amp;
    sn.snr_db = pk.snr_db; sn.rpm = pk.rpm;
    sn.npeaks = pk.count;
    for (int i = 0; i < pk.count; i++) sn.top[i] = pk.top[i];
    sn.fs_set = (float)st.fs; sn.fs_meas = emaFs; sn.fs_use = fsUse;
    sn.fft_n = s_n; sn.fft_n_wanted = st.fft_n; sn.avg_k = avgCount;
    sn.cap_ms = capUsAcc / 1000.0f / avgCount;
    sn.fft_ms = fftUsAcc / 1000.0f / avgCount;
    sn.clipped = clipAcc; sn.raw_min = rmin; sn.raw_max = rmax; sn.raw_mean = rmean * invK;
    if (clipAcc > 0) warn |= W_CLIP;
    if (!useMeas && emaFs > 0) warn |= W_FS;
    if (!pk.found || pk.snr_db < 3.0f || pk.amp_raw < 0.003f) warn |= W_LOW;
    if (fabsf(sn.i_dc) < 0.05f) warn |= W_NOI;
    if (wantAllocWarn && s_n != st.fft_n) warn |= W_ALLOC;
    sn.warn = warn;
    Snapshot copy = sn;
    xSemaphoreGive(s_mtx);

    rec_feed(copy, st);
    avgCount = 0;
    vTaskDelay(pdMS_TO_TICKS(10));
  }
}

// ---- Public API ---------------------------------------------------------------------
void meas_begin() {
  s_mtx = xSemaphoreCreateMutex();
  memset(&s_snap, 0, sizeof(s_snap));
  memset(&s_traces, 0, sizeof(s_traces));
  memset(&s_rec, 0, sizeof(s_rec));
  xTaskCreatePinnedToCore(task, "dsp", 10240, nullptr, 2, nullptr, 1);
}

bool meas_get(Snapshot& out, Traces* tr) {
  xSemaphoreTake(s_mtx, portMAX_DELAY);
  out = s_snap;
  if (tr) *tr = s_traces;
  xSemaphoreGive(s_mtx);
  return out.valid;
}

void meas_set_hold(bool h) { set_hold_flag(h); }

bool meas_zero_cal_start() {
  if (s_zeroReq) return false;
  s_zeroReq = true;
  return true;
}

RecResult meas_record_start(float throttle, float tach, const char* note) {
  Settings st; settings_get(st);
  if (s_rec.on) return REC_BUSY;
  if (s_hold) return REC_HOLD;
  memset(&s_rec, 0, sizeof(s_rec));
  s_rec.m = st.captures; s_rec.throttle = throttle; s_rec.tach = tach;
  strncpy(s_rec.note, note ? note : "", sizeof(s_rec.note) - 1);
  xSemaphoreTake(s_mtx, portMAX_DELAY);
  s_snap.rec_on = true; s_snap.rec_i = 0; s_snap.rec_m = s_rec.m;
  xSemaphoreGive(s_mtx);
  s_rec.skipFirst = true;
  s_rec.on = true;                                // last: the task starts feeding now
  return REC_OK;
}
