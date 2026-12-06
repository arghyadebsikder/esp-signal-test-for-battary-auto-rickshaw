#include "settings.h"
#include "config.h"
#include <Arduino.h>
#include <Preferences.h>
#include <string.h>

static Preferences s_prefs;
static Settings s_set;
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;

static float clampf(float v, float lo, float hi) {
  if (!(v == v)) return lo;           // NaN
  return v < lo ? lo : (v > hi ? hi : v);
}

// Snap v to the nearest entry of an allowed list.
static uint32_t snap(uint32_t v, const uint32_t* list, int n) {
  uint32_t best = list[0];
  for (int i = 1; i < n; i++) {
    uint32_t d1 = v > list[i] ? v - list[i] : list[i] - v;
    uint32_t d0 = v > best ? v - best : best - v;
    if (d1 < d0) best = list[i];
  }
  return best;
}

void settings_defaults(Settings& s) {
  memset(&s, 0, sizeof(s));
  s.sens = DEF_SENS_MV_PER_A;
  s.r1k = DEF_R1_K; s.r2k = DEF_R2_K; s.r3k = DEF_R3_K; s.c1nf = DEF_C1_NF;
  s.zero_mv = DEF_ZERO_MV; s.gain = DEF_GAIN;
  s.pole_pairs = DEF_POLE_PAIRS; s.comm_k = DEF_COMM_K;
  s.fs = DEF_FS; s.fft_n = DEF_FFT_N; s.fmin = DEF_FMIN; s.fmax = DEF_FMAX;
  s.avg = DEF_AVG; s.comp = DEF_COMP;
  s.err_limit = DEF_ERR_LIMIT; s.snr_limit = DEF_SNR_LIMIT; s.captures = DEF_CAPTURES; s.pub_hz = DEF_PUB_HZ;
}

void settings_clamp(Settings& s) {
  s.sens = clampf(s.sens, 5, 1000);
  s.r1k = clampf(s.r1k, 0.1f, 1000);
  s.r2k = clampf(s.r2k, 0.1f, 1000);
  s.r3k = clampf(s.r3k, 0.01f, 1000);
  s.c1nf = clampf(s.c1nf, 0.1f, 100000);
  s.zero_mv = clampf(s.zero_mv, 0, 3300);
  s.gain = clampf(s.gain, 0.5f, 2.0f);
  s.pole_pairs = (uint8_t)clampf(s.pole_pairs, 1, 60);
  s.comm_k = (uint8_t)clampf(s.comm_k, 1, 24);
  static const uint32_t fsList[] = {20000, 40000, 50000, 80000};
  static const uint32_t nList[] = {2048, 4096, 8192, 16384};
  s.fs = snap(s.fs, fsList, 4);
  s.fft_n = (uint16_t)snap(s.fft_n, nList, 4);
  s.fmin = (uint16_t)clampf(s.fmin, 50, 15000);
  s.fmax = (uint16_t)clampf(s.fmax, 100, 20000);
  if (s.fmax > s.fs / 2 - 200) s.fmax = (uint16_t)(s.fs / 2 - 200);
  if (s.fmin + 200 > s.fmax) s.fmin = (uint16_t)(s.fmax > 250 ? s.fmax - 200 : 50);
  s.avg = (uint8_t)clampf(s.avg, 1, 10);
  s.comp = s.comp ? 1 : 0;
  s.err_limit = clampf(s.err_limit, 0.1f, 50);
  s.snr_limit = clampf(s.snr_limit, 0, 60);
  s.captures = (uint8_t)clampf(s.captures, 1, 20);
  s.pub_hz = (uint8_t)clampf(s.pub_hz, 1, 5);
}

static void load() {
  Settings s;
  settings_defaults(s);
  s_prefs.begin("sigtest", true);
  s.sens = s_prefs.getFloat("sens", s.sens);
  s.r1k = s_prefs.getFloat("r1k", s.r1k);
  s.r2k = s_prefs.getFloat("r2k", s.r2k);
  s.r3k = s_prefs.getFloat("r3k", s.r3k);
  s.c1nf = s_prefs.getFloat("c1nf", s.c1nf);
  s.zero_mv = s_prefs.getFloat("zero", s.zero_mv);
  s.gain = s_prefs.getFloat("gain", s.gain);
  s.pole_pairs = s_prefs.getUChar("pp", s.pole_pairs);
  s.comm_k = s_prefs.getUChar("k", s.comm_k);
  s.fs = s_prefs.getUInt("fs", s.fs);
  s.fft_n = s_prefs.getUShort("n", s.fft_n);
  s.fmin = s_prefs.getUShort("fmin", s.fmin);
  s.fmax = s_prefs.getUShort("fmax", s.fmax);
  s.avg = s_prefs.getUChar("avg", s.avg);
  s.comp = s_prefs.getUChar("comp", s.comp);
  s.err_limit = s_prefs.getFloat("errlim", s.err_limit);
  s.snr_limit = s_prefs.getFloat("snrlim", s.snr_limit);
  s.captures = s_prefs.getUChar("caps", s.captures);
  s.pub_hz = s_prefs.getUChar("pubhz", s.pub_hz);
  s_prefs.end();
  settings_clamp(s);
  s_set = s;
}

static void save(const Settings& s) {
  s_prefs.begin("sigtest", false);
  s_prefs.putFloat("sens", s.sens);
  s_prefs.putFloat("r1k", s.r1k);
  s_prefs.putFloat("r2k", s.r2k);
  s_prefs.putFloat("r3k", s.r3k);
  s_prefs.putFloat("c1nf", s.c1nf);
  s_prefs.putFloat("zero", s.zero_mv);
  s_prefs.putFloat("gain", s.gain);
  s_prefs.putUChar("pp", s.pole_pairs);
  s_prefs.putUChar("k", s.comm_k);
  s_prefs.putUInt("fs", s.fs);
  s_prefs.putUShort("n", s.fft_n);
  s_prefs.putUShort("fmin", s.fmin);
  s_prefs.putUShort("fmax", s.fmax);
  s_prefs.putUChar("avg", s.avg);
  s_prefs.putUChar("comp", s.comp);
  s_prefs.putFloat("errlim", s.err_limit);
  s_prefs.putFloat("snrlim", s.snr_limit);
  s_prefs.putUChar("caps", s.captures);
  s_prefs.putUChar("pubhz", s.pub_hz);
  s_prefs.end();
}

void settings_begin() { load(); }

void settings_get(Settings& out) {
  portENTER_CRITICAL(&s_mux);
  out = s_set;
  portEXIT_CRITICAL(&s_mux);
}

void settings_set(Settings s) {
  settings_clamp(s);
  portENTER_CRITICAL(&s_mux);
  s_set = s;
  portEXIT_CRITICAL(&s_mux);
  save(s);                      // NVS write outside the critical section
}

void settings_reset() {
  Settings s;
  settings_defaults(s);
  settings_set(s);
}
