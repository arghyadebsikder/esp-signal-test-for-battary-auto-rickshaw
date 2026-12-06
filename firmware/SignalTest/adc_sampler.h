// adc_sampler.h - burst capture with the ESP-IDF adc_continuous driver (ADC1, GPIO34).
#pragma once
#include <stdint.h>

struct BurstInfo {
  int      count;       // samples delivered
  float    fs_meas;     // sample rate estimated from timestamps (0 if unknown)
  float    cap_ms;      // wall time of the capture
  uint32_t clipped;     // samples at/near the ADC rails
  uint16_t raw_min, raw_max;
  float    raw_mean;
};

bool adc_sampler_init(uint32_t fs_hz);      // (re)configures; safe to call repeatedly
void adc_sampler_deinit();
bool adc_sampler_ready();
// Captures n samples (after discarding the start-up ones). Returns false on
// driver error, timeout or DMA overflow (caller retries).
bool adc_sampler_capture(uint16_t* raw, int n, BurstInfo& info);
// Raw 12-bit code -> millivolts at the pin (eFuse line-fitting calibration,
// or a linear approximation if the chip has no calibration data).
uint16_t adc_raw_to_mv(uint16_t raw);
bool adc_sampler_calibrated();
