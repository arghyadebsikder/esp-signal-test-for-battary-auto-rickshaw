// dsp.cpp - see dsp.h. Definitions worth knowing:
//
//  * Amplitude per bin = 2*|X[k]| / sum(w), with X the FFT of the Hann-windowed
//    AC current in amps. For a sine of amplitude A on a bin centre this equals A.
//  * Peak frequency: the strongest bin in [fmin,fmax], refined by fitting a
//    parabola through the dB magnitudes of the bin and its two neighbours.
//  * SNR = 20*log10(peak amplitude / noise floor), where the noise floor is the
//    MEDIAN bin amplitude inside the search band, excluding +-5 bins around the
//    peak (the Hann main lobe is only +-2 bins wide). The median ignores the
//    harmonics and other lines, which are a small fraction of the band's bins.
//    It sits ~1.6 dB below the mean noise amplitude of Gaussian noise.
#include "dsp.h"
#include "fft.h"
#include <math.h>
#include <algorithm>

static const float kTiny = 1e-9f;

float dsp_rpm_from_hz(float hz, int pp, int k) {
  if (pp < 1 || k < 1) return 0.0f;
  return hz * 60.0f / (float)(k * pp);
}

float dsp_comp_gain(float f, float fc) {
  if (fc <= 0.0f) return 1.0f;
  float r = f / fc;
  return sqrtf(1.0f + r * r);
}

void dsp_time_and_spectrum(float* re, float* im, const DspCfg& c, DspTime& t) {
  const int n = c.n;
  double sum = 0.0;
  for (int i = 0; i < n; i++) sum += re[i];
  const float mean = (float)(sum / n);
  t.mean_mv = mean;
  t.i_dc = (mean - c.zero_mv) * c.a_per_mv;

  // AC part in amps (the sign of a_per_mv does not matter for rms/pp/spectrum).
  double sq = 0.0;
  float lo = 1e30f, hi = -1e30f;
  for (int i = 0; i < n; i++) {
    float a = (re[i] - mean) * c.a_per_mv;
    re[i] = a;
    sq += (double)a * a;
    if (a < lo) lo = a;
    if (a > hi) hi = a;
  }
  t.rms = (float)sqrt(sq / n);
  t.pp = hi - lo;

  // Hann window w[i] = 0.5 - 0.5*cos(2*pi*i/n); sum(w) = n/2.
  for (int i = 0; i < n; i++) {
    re[i] *= 0.5f - 0.5f * fft_cos(i);
    im[i] = 0.0f;
  }
  fft_forward(re, im);
  const float scale = 2.0f / (0.5f * n);
  for (int k = 0; k < n / 2; k++) {
    re[k] = scale * sqrtf(re[k] * re[k] + im[k] * im[k]);   // in place: only reads index k
  }
}

static inline float db_of(float a) { return 20.0f * log10f(a > kTiny ? a : kTiny); }

void dsp_find_peaks(const float* mag, float* scratch, const DspCfg& c, DspPeaks& out) {
  out.found = false; out.hz = out.amp = out.amp_raw = out.floor_amp = out.snr_db = out.rpm = 0;
  out.count = 0;
  const int bins = c.n / 2;
  const float binHz = c.fs / c.n;
  int lo = (int)ceilf(c.fmin / binHz), hi = (int)floorf(c.fmax / binHz);
  if (lo < 2) lo = 2;
  if (hi > bins - 2) hi = bins - 2;
  if (hi - lo < 12) return;

  int pk = lo;
  for (int k = lo; k <= hi; k++) if (mag[k] > mag[pk]) pk = k;

  // Noise floor: median of the band without the peak neighbourhood.
  int cnt = 0;
  for (int k = lo; k <= hi; k++) if (abs(k - pk) > 5) scratch[cnt++] = mag[k];
  float floorAmp = kTiny;
  if (cnt >= 8) {
    std::nth_element(scratch, scratch + cnt / 2, scratch + cnt);
    floorAmp = scratch[cnt / 2];
    if (floorAmp < kTiny) floorAmp = kTiny;
  }

  // Top lines: greedy strongest local maxima at least 3 bins apart.
  int chosen[DSP_MAX_PEAKS];
  int nc = 0;
  while (nc < DSP_MAX_PEAKS) {
    int best = -1;
    for (int k = lo; k <= hi; k++) {
      if (!(mag[k] > mag[k - 1] && mag[k] >= mag[k + 1])) continue;
      bool near = false;
      for (int j = 0; j < nc; j++) if (abs(k - chosen[j]) < 3) near = true;
      if (near) continue;
      if (best < 0 || mag[k] > mag[best]) best = k;
    }
    if (best < 0) break;
    chosen[nc++] = best;
  }
  if (nc == 0) return;

  for (int i = 0; i < nc; i++) {
    const int k = chosen[i];
    const float a = db_of(mag[k - 1]), b = db_of(mag[k]), d = db_of(mag[k + 1]);
    float den = a - 2.0f * b + d, delta = 0.0f;
    if (den < -1e-6f) delta = 0.5f * (a - d) / den;     // parabola vertex offset in bins
    if (delta > 0.5f) delta = 0.5f;
    if (delta < -0.5f) delta = -0.5f;
    const float hz = (k + delta) * binHz;
    const float dbPk = b - 0.25f * (a - d) * delta;
    const float ampRaw = powf(10.0f, dbPk / 20.0f);
    DspPeak& p = out.top[i];
    p.hz = hz;
    p.db = dbPk;
    p.amp = ampRaw * (c.comp ? dsp_comp_gain(hz, c.fc) : 1.0f);
    p.rpm = dsp_rpm_from_hz(hz, c.pole_pairs, c.comm_k);
    if (i == 0) out.amp_raw = ampRaw;
  }
  out.count = nc;
  out.found = true;
  out.hz = out.top[0].hz;
  out.amp = out.top[0].amp;
  out.rpm = out.top[0].rpm;
  out.floor_amp = floorAmp;
  out.snr_db = db_of(out.amp_raw) - db_of(floorAmp);
}
