// fft.cpp - iterative decimation-in-time radix-2 FFT.
// One table of n/2 cosines serves for twiddles (cos and, via a quarter-wave
// shift, sin) and for the Hann window, so memory cost is only n*2 bytes.
#include "fft.h"
#include <math.h>
#include <stdlib.h>

static float* s_cos = nullptr;   // s_cos[k] = cos(2*pi*k/n), k = 0 .. n/2-1
static int    s_n   = 0;

bool fft_init(int n) {
  fft_free();
  if (n < 8 || n > 32768 || (n & (n - 1)) != 0) return false;
  s_cos = (float*)malloc(sizeof(float) * (n / 2));
  if (!s_cos) return false;
  s_n = n;
  for (int k = 0; k < n / 2; k++) s_cos[k] = (float)cos(2.0 * M_PI * k / n);
  return true;
}

void fft_free() {
  free(s_cos);
  s_cos = nullptr;
  s_n = 0;
}

int fft_size() { return s_n; }

float fft_cos(int i) {
  if (i < 0) i = -i;
  i %= s_n;
  if (i > s_n / 2) i = s_n - i;        // cos is symmetric about pi
  if (i == s_n / 2) return -1.0f;      // table only holds 0 .. n/2-1
  return s_cos[i];
}

// sin(2*pi*k/n) = cos(2*pi*(k - n/4)/n); for k < n/4 mirror the argument.
static inline float sin_idx(int k, int quarter) {
  return s_cos[k >= quarter ? k - quarter : quarter - k];
}

void fft_forward(float* re, float* im) {
  const int n = s_n;
  // Bit-reversal permutation.
  for (int i = 1, j = 0; i < n; i++) {
    int bit = n >> 1;
    for (; j & bit; bit >>= 1) j ^= bit;
    j ^= bit;
    if (i < j) {
      float t = re[i]; re[i] = re[j]; re[j] = t;
      t = im[i]; im[i] = im[j]; im[j] = t;
    }
  }
  const int quarter = n / 4;
  for (int len = 2; len <= n; len <<= 1) {
    const int half = len >> 1;
    const int step = n / len;
    for (int base = 0; base < n; base += len) {
      for (int j = 0; j < half; j++) {
        const int k = j * step;                 // twiddle W = cos(a) - i sin(a)
        const float wr = s_cos[k];
        const float wi = -sin_idx(k, quarter);
        const int a = base + j, b = a + half;
        const float tr = re[b] * wr - im[b] * wi;
        const float ti = re[b] * wi + im[b] * wr;
        re[b] = re[a] - tr; im[b] = im[a] - ti;
        re[a] += tr;        im[a] += ti;
      }
    }
  }
}
