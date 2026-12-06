// settings.h - user-changeable measurement configuration, stored in NVS (Preferences).
// (Wi-Fi credentials and the PIN are stored by wifi_setup / pin_code instead.)
// Readers always work on a copy (settings_get), so no one holds the lock long.
#pragma once
#include <stdint.h>
#include <math.h>

struct Settings {
  // Current sensor and signal chain
  float   sens;           // sensor sensitivity, mV per A
  float   r1k, r2k;       // divider resistors, kOhm (r1 top, r2 bottom)
  float   r3k;            // RC filter series resistor, kOhm
  float   c1nf;           // RC filter capacitor, nF
  float   zero_mv;        // pin mV at 0 A
  float   gain;           // gain trim from a known-current calibration
  // Motor
  uint8_t pole_pairs;
  uint8_t comm_k;         // commutations per electrical cycle
  // Acquisition / DSP
  uint32_t fs;            // ADC sample rate, Hz
  uint16_t fft_n;
  uint16_t fmin, fmax;    // search band, Hz
  uint8_t  avg;           // bursts averaged per published spectrum
  uint8_t  comp;          // 1 = compensate amplitudes for filter roll-off
  // Test
  float    err_limit;     // pass limit, percent
  float    snr_limit;     // pass limit, dB
  uint8_t  captures;      // bursts per recorded point
  uint8_t  pub_hz;        // live messages per second (1..5)
};

void settings_begin();                       // load from NVS (defaults on first boot)
void settings_get(Settings& out);
void settings_set(Settings s);               // clamps, stores, saves to NVS
void settings_defaults(Settings& s);
void settings_reset();                       // factory defaults + save
void settings_clamp(Settings& s);            // enforce all ranges

// JSON side (settings_json.cpp), used by the cloud link.
class JsonBuf;
void settings_to_json(JsonBuf& o, const Settings& s);              // {"sens":..} plus derived values
// Applies every recognised field present in `json` on top of `s`. Returns the
// number of fields found; sets err (non-empty) when a field has a wrong type.
int  settings_from_json(const char* json, Settings& s, const char*& err);

// Derived values (also shown live in the UI).
inline float settings_ratio(const Settings& s) { return s.r2k / (s.r1k + s.r2k); }
inline float settings_mv_per_a_pin(const Settings& s) { return s.sens * settings_ratio(s); }
// Filter corner. The divider R1||R2 is in series with R3 as seen by C1, so the
// corner is lower than the naive 1/(2*pi*R3*C1):
//   fc = 1 / (2*pi * (R1||R2 + R3) * C1)   ->  10k||20k = 6.67k, +1k = 7.67k, 15 nF => 1.38 kHz
inline float settings_fc(const Settings& s) {
  float rp = (s.r1k * s.r2k) / (s.r1k + s.r2k);
  float r_ohm = (rp + s.r3k) * 1000.0f;
  return 1.0f / (2.0f * (float)M_PI * r_ohm * s.c1nf * 1e-9f);
}
// Amps per pin mV, including gain trim.
inline float settings_a_per_mv(const Settings& s) { return s.gain / settings_mv_per_a_pin(s); }
