// Host test for fft.cpp + dsp.cpp.
// Build and run:  g++ -O2 -std=c++17 -I../firmware/SignalTest dsp_test.cpp ../firmware/SignalTest/fft.cpp ../firmware/SignalTest/dsp.cpp -o dsp_test && ./dsp_test
#include "fft.h"
#include "dsp.h"
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <random>
#include <vector>

static int g_fail = 0;
#define CHECK(cond, ...) do { if (!(cond)) { g_fail++; printf("  FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

// FFT against a naive DFT on random data.
static void test_fft() {
  const int n = 64;
  fft_init(n);
  std::mt19937 rng(1);
  std::normal_distribution<float> nd(0, 1);
  std::vector<float> re(n), im(n), r0(n), i0(n);
  for (int i = 0; i < n; i++) { re[i] = r0[i] = nd(rng); im[i] = i0[i] = nd(rng); }
  fft_forward(re.data(), im.data());
  double maxerr = 0;
  for (int k = 0; k < n; k++) {
    double sr = 0, si = 0;
    for (int t = 0; t < n; t++) {
      double a = -2.0 * M_PI * k * t / n;
      sr += r0[t] * cos(a) - i0[t] * sin(a);
      si += r0[t] * sin(a) + i0[t] * cos(a);
    }
    maxerr = fmax(maxerr, fmax(fabs(sr - re[k]), fabs(si - im[k])));
  }
  printf("FFT vs naive DFT (n=64): max abs error %.2e\n", maxerr);
  CHECK(maxerr < 1e-3, "fft mismatch");
}

struct Tone { double hz, amp_a; };

// Synthesise the ADC pin voltage (mV) for given current tones, run the DSP chain.
static void run_case(const char* name, double f0, double a0, int n, double fs, int avg, double noise_ma) {
  const double sens = 66.0, ratio = 20.0 / 30.0, zero_mv = 1650.0 + 7.3, dc_a = 4.2;
  const double mv_per_a = sens * ratio;
  std::vector<Tone> tones = {{f0, a0}, {3 * f0, a0 / 3}, {24000.0, 0.05}};  // fundamental, 3rd harmonic, PWM tone
  DspCfg c{};
  c.fs = (float)fs; c.n = n; c.fmin = 500; c.fmax = 8000;
  c.a_per_mv = (float)(1.0 / mv_per_a); c.zero_mv = (float)zero_mv;
  c.fc = 1380; c.comp = true; c.pole_pairs = 7; c.comm_k = 6;
  fft_init(n);
  std::vector<float> re(n), im(n), acc(n / 2, 0.f), mag(n / 2), scr(n / 2);
  std::mt19937 rng(42);
  std::normal_distribution<double> nd(0, noise_ma / 1000.0);
  DspTime t{};
  for (int b = 0; b < avg; b++) {
    double ph = (b * 1.234);
    for (int i = 0; i < n; i++) {
      double a = dc_a + nd(rng);
      for (auto& tn : tones) a += tn.amp_a * sin(2 * M_PI * tn.hz * i / fs + ph);
      double mv = zero_mv + a * mv_per_a;
      re[i] = (float)(floor(mv / 0.8 + 0.5) * 0.8);  // ~12-bit ADC quantisation
    }
    dsp_time_and_spectrum(re.data(), im.data(), c, t);
    for (int k = 0; k < n / 2; k++) acc[k] += re[k] * re[k];
  }
  for (int k = 0; k < n / 2; k++) mag[k] = sqrtf(acc[k] / avg);
  DspPeaks p{};
  dsp_find_peaks(mag.data(), scr.data(), c, p);
  double rpm_expected = f0 * 60.0 / 42.0;
  printf("%-34s f=%.2f Hz (exp %.0f) rpm=%.1f (exp %.0f) amp=%.3f A raw %.3f SNR=%.1f dB floor=%.2f mA Idc=%.2f A rms=%.3f A\n",
         name, p.hz, f0, p.rpm, rpm_expected, p.amp, p.amp_raw, p.snr_db, p.floor_amp * 1000, t.i_dc, t.rms);
  CHECK(p.found, "no peak found");
  CHECK(fabs(p.hz - f0) <= 1.0, "peak %.2f Hz not within 1 Hz of %.0f", p.hz, f0);
  CHECK(fabs(p.rpm - rpm_expected) <= 3.0, "rpm %.1f not within 3 of %.1f", p.rpm, rpm_expected);
  CHECK(p.snr_db > 10 && p.snr_db < 90, "snr %.1f dB not sensible", p.snr_db);
  CHECK(fabs(p.amp_raw - a0) < 0.05 * a0, "amplitude %.3f vs %.3f", p.amp_raw, a0);
  CHECK(fabs(t.i_dc - dc_a) < 0.02, "dc current %.3f vs %.2f", t.i_dc, dc_a);
  bool harm = false;
  for (int i = 0; i < p.count; i++) if (fabs(p.top[i].hz - 3 * f0) < 3.0 || 3 * f0 > 8000) harm = true;
  CHECK(harm, "3rd harmonic not among top peaks");
  CHECK(p.top[0].hz == p.hz, "top[0] is not the peak");
}

int main() {
  test_fft();
  run_case("2100 Hz  N=8192 fs=40k", 2100, 0.20, 8192, 40000, 1, 30);
  run_case("4900 Hz  N=8192 fs=40k", 4900, 0.20, 8192, 40000, 1, 30);
  run_case(" 600 Hz  N=8192 fs=40k", 600, 0.20, 8192, 40000, 1, 30);
  run_case("2100 Hz  N=8192 fs=40k avg=5", 2100, 0.20, 8192, 40000, 5, 30);
  run_case("2100 Hz  N=4096 fs=20k", 2100, 0.20, 4096, 20000, 1, 30);
  run_case("3333.3 Hz N=2048 fs=50k", 3333.3, 0.30, 2048, 50000, 1, 30);
  printf(g_fail ? "\nRESULT: %d check(s) FAILED\n" : "\nRESULT: ALL PASSED\n", g_fail);
  return g_fail ? 1 : 0;
}
