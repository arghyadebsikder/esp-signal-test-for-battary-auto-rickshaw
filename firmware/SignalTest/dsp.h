// dsp.h - ripple analysis maths. No Arduino headers (host-testable, see tools/dsp_test.cpp).
#pragma once
#include <stdint.h>

#define DSP_MAX_PEAKS 5

struct DspCfg {
  float fs;          // sample rate in Hz used for frequency maths
  int   n;           // FFT size (fft_init(n) must have been called)
  float fmin, fmax;  // peak search band, Hz
  float a_per_mv;    // amps per mV at the pin = gain / (sensor_mV_per_A * divider_ratio)
  float zero_mv;     // pin mV at 0 A
  float fc;          // anti-alias filter corner, Hz
  bool  comp;        // compensate reported peak amplitudes for the filter roll-off
  int   pole_pairs;
  int   comm_k;      // commutations per electrical cycle
};

struct DspTime {     // time-domain results of one burst
  float mean_mv;     // mean pin voltage
  float i_dc;        // DC current, A
  float rms;         // RMS of the AC part, A
  float pp;          // peak-to-peak of the AC part, A
};

struct DspPeak { float hz, db, amp, rpm; };  // db: uncompensated dB re 1 A; amp: A (compensated if cfg.comp)

struct DspPeaks {
  bool  found;
  float hz;          // interpolated peak frequency
  float amp;         // peak amplitude, A (compensated if cfg.comp)
  float amp_raw;     // peak amplitude as measured (uncompensated)
  float floor_amp;   // noise floor amplitude (median), A
  float snr_db;      // 20*log10(amp_raw / floor_amp)
  float rpm;
  int   count;
  DspPeak top[DSP_MAX_PEAKS];
};

float dsp_rpm_from_hz(float hz, int pole_pairs, int comm_k);
float dsp_comp_gain(float f, float fc);   // 1/|H(f)| of a first-order low-pass

// Step 1. re[] holds n samples in pin mV, im[] is scratch (n floats).
// Computes DC / AC stats, applies a Hann window and the FFT.
// On return re[0 .. n/2-1] holds the single-sided amplitude spectrum in amps
// (a pure sine of amplitude A at a bin centre reads A). re/im are clobbered.
void dsp_time_and_spectrum(float* re, float* im, const DspCfg& c, DspTime& t);

// Step 2. mag[] = amplitude spectrum (n/2 values, possibly averaged),
// scratch[] = n/2 floats. Finds the peak, SNR and the top-5 lines.
void dsp_find_peaks(const float* mag, float* scratch, const DspCfg& c, DspPeaks& out);
