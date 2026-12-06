// adc_sampler.cpp
// Uses adc_continuous directly (the Arduino analogContinuous wrapper averages
// per frame, which would destroy the 40 kHz signal).
//
// Sample-rate estimate: the DMA delivers frames as they fill. We timestamp each
// read with micros() and compute  fs = (samples between first and last read) /
// (time between those reads).  Both ends are frame arrivals, so the frame
// quantisation cancels; the error is only the arrival jitter (~1 ms over ~200 ms).
#include "adc_sampler.h"
#include "config.h"
#include <Arduino.h>
#include "esp_idf_version.h"
#include "esp_adc/adc_continuous.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"

#ifndef SOC_ADC_DIGI_RESULT_BYTES
#define SOC_ADC_DIGI_RESULT_BYTES 2
#endif

static const uint32_t FRAME_BYTES = 512;          // one DMA frame (256 samples)
static const uint32_t POOL_BYTES  = 8192;         // ring buffer: ~100 ms at 40 kHz

static adc_continuous_handle_t s_handle = nullptr;
static adc_cali_handle_t       s_cali = nullptr;
static uint16_t                s_lut[4096];        // raw -> mV
static bool                    s_lut_ready = false;
static bool                    s_cali_ok = false;
static volatile bool           s_overflow = false;

// Called from ISR context when the DMA pool overflowed (we were too slow).
static bool IRAM_ATTR on_pool_overflow(adc_continuous_handle_t, const adc_continuous_evt_data_t*, void*) {
  s_overflow = true;
  return false;
}

static void build_lut() {
  if (s_lut_ready) return;
  adc_cali_line_fitting_config_t cc;
  memset(&cc, 0, sizeof(cc));
  cc.unit_id = ADC_UNIT_1;
  cc.atten = ADC_ATTEN_DB_12;
  cc.bitwidth = ADC_BITWIDTH_12;
  s_cali_ok = (adc_cali_create_scheme_line_fitting(&cc, &s_cali) == ESP_OK);
  for (int r = 0; r < 4096; r++) {
    int mv = 0;
    if (s_cali_ok && adc_cali_raw_to_voltage(s_cali, r, &mv) == ESP_OK) {
      // ok
    } else {
      mv = (int)(r * 3100.0f / 4095.0f);          // rough 0..3.1 V span at 12 dB
    }
    if (mv < 0) mv = 0;
    s_lut[r] = (uint16_t)mv;
  }
  s_lut_ready = true;
}

uint16_t adc_raw_to_mv(uint16_t raw) {
  if (!s_lut_ready) build_lut();
  return s_lut[raw & 0x0FFF];
}

bool adc_sampler_calibrated() { return s_cali_ok; }
bool adc_sampler_ready() { return s_handle != nullptr; }

void adc_sampler_deinit() {
  if (!s_handle) return;
  adc_continuous_stop(s_handle);
  adc_continuous_deinit(s_handle);
  s_handle = nullptr;
}

bool adc_sampler_init(uint32_t fs_hz) {
  adc_sampler_deinit();
  build_lut();

  adc_continuous_handle_cfg_t hc;
  memset(&hc, 0, sizeof(hc));
  hc.max_store_buf_size = POOL_BYTES;
  hc.conv_frame_size = FRAME_BYTES;
  if (adc_continuous_new_handle(&hc, &s_handle) != ESP_OK) { s_handle = nullptr; return false; }

  adc_digi_pattern_config_t pat;
  memset(&pat, 0, sizeof(pat));
  pat.atten = ADC_ATTEN_DB_12;
  pat.channel = ADC_CHANNEL_INDEX;
  pat.unit = ADC_UNIT_1;
  pat.bit_width = ADC_BITWIDTH_12;

  adc_continuous_config_t dc;
  memset(&dc, 0, sizeof(dc));
  dc.pattern_num = 1;
  dc.adc_pattern = &pat;
  dc.sample_freq_hz = fs_hz;
  dc.conv_mode = ADC_CONV_SINGLE_UNIT_1;
  // Needed up to IDF 5.x. IDF 6 (arduino-esp32 core 4.x) deprecates this field and ignores it:
  // the classic ESP32 always outputs TYPE1, which is what the parser below expects.
#if ESP_IDF_VERSION < ESP_IDF_VERSION_VAL(6, 0, 0)
  dc.format = ADC_DIGI_OUTPUT_FORMAT_TYPE1;
#endif
  if (adc_continuous_config(s_handle, &dc) != ESP_OK) { adc_sampler_deinit(); return false; }

  adc_continuous_evt_cbs_t cbs;
  memset(&cbs, 0, sizeof(cbs));
  cbs.on_pool_ovf = on_pool_overflow;
  adc_continuous_register_event_callbacks(s_handle, &cbs, nullptr);
  return true;
}

// Throw away anything left in the driver pool from the previous burst. Must be done while
// the driver is STOPPED: adc_continuous_read() on a stopped driver only logs
// "The driver is already stopped" (that was the error flood in the serial log).
static void flush_stopped() {
  adc_continuous_flush_pool(s_handle);
}

bool adc_sampler_capture(uint16_t* raw, int n, BurstInfo& info) {
  memset(&info, 0, sizeof(info));
  if (!s_handle) return false;
  s_overflow = false;
  flush_stopped();
  if (adc_continuous_start(s_handle) != ESP_OK) return false;

  const uint32_t tStart = micros();
  // Generous timeout: 3x the nominal duration + 300 ms.
  uint32_t fsGuess = 20000;                      // only for the timeout, worst case
  const uint32_t timeoutUs = (uint32_t)((uint64_t)(n + ADC_DISCARD_SAMPLES) * 3000000ULL / fsGuess) + 300000;

  uint8_t buf[FRAME_BYTES * 2];
  int discarded = 0, got_total = 0, stored = 0;
  uint32_t t0 = 0, tLast = 0;
  int c0 = -1, cLast = 0;
  uint32_t clipped = 0, sum = 0;
  uint16_t rmin = 4095, rmax = 0;
  bool ok = true;

  while (stored < n) {
    uint32_t len = 0;
    esp_err_t r = adc_continuous_read(s_handle, buf, sizeof(buf), &len, 50);
    const uint32_t now = micros();
    if (r == ESP_ERR_TIMEOUT) {
      if (now - tStart > timeoutUs) { ok = false; break; }
      continue;
    }
    if (r != ESP_OK) { ok = false; break; }
    int post = 0;                                // samples of this read that count
    for (uint32_t i = 0; i + 1 < len; i += SOC_ADC_DIGI_RESULT_BYTES) {
      if (discarded < ADC_DISCARD_SAMPLES) { discarded++; continue; }
      uint16_t v = (uint16_t)(buf[i] | (buf[i + 1] << 8)) & 0x0FFF;   // type1: bits 0..11 = data
      post++;
      if (stored < n) {
        raw[stored++] = v;
        if (v <= 5 || v >= 4090) clipped++;
        if (v < rmin) rmin = v;
        if (v > rmax) rmax = v;
        sum += v;
      }
    }
    if (post > 0) {
      got_total += post;
      if (c0 < 0) { c0 = got_total; t0 = now; }  // reference point: first read with kept data
      cLast = got_total; tLast = now;
    }
    if (now - tStart > timeoutUs) { ok = false; break; }
  }
  adc_continuous_stop(s_handle);

  if (s_overflow) ok = false;
  if (!ok || stored < n) return false;
  info.count = stored;
  info.cap_ms = (micros() - tStart) / 1000.0f;
  info.clipped = clipped;
  info.raw_min = rmin; info.raw_max = rmax;
  info.raw_mean = (float)sum / stored;
  if (c0 >= 0 && cLast - c0 > 1000 && tLast > t0)
    info.fs_meas = (float)(cLast - c0) * 1e6f / (float)(tLast - t0);
  return true;
}
