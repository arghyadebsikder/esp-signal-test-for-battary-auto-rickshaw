// fft.h - tiny in-place radix-2 float FFT. No Arduino headers (host-testable).
#pragma once

// Allocate the twiddle table for size n (power of two, 8..32768).
// Safe to call again with another n. Returns false if out of memory or n invalid
// (in that case the previous plan, if any, is released).
bool fft_init(int n);
void fft_free();
int  fft_size();

// cos(2*pi*i/n) for any integer i, from the table (used for the Hann window).
float fft_cos(int i);

// Forward complex FFT of re[]/im[] (both length n), in place, unscaled.
void fft_forward(float* re, float* im);
