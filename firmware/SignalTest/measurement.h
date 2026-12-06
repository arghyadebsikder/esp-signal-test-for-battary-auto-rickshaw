// measurement.h - the DSP task, the published Snapshot and the recording logic.
// The network side never touches the working buffers: it copies the snapshot
// (and the small decimated traces) under a mutex.
#pragma once
#include <stdint.h>
#include "config.h"
#include "dsp.h"

enum WarnBits {
  W_CLIP  = 1,    // ADC clipping
  W_FS    = 2,    // measured sample rate differs >20 % from the setting
  W_LOW   = 4,    // low signal (peak not clearly above the noise)
  W_NOI   = 8,    // no current flowing
  W_ALLOC = 16,   // requested FFT size did not fit in RAM, using a smaller one
  W_ADC   = 32    // ADC driver error
};

struct Snapshot {
  bool     valid;          // at least one result published
  uint32_t seq;            // increments on every published result
  uint32_t t_ms;           // millis() of publication
  float    mean_mv, i_dc, rms, pp;
  float    pk_hz, pk_amp, floor_amp, snr_db, rpm;
  bool     pk_found;
  int      npeaks;
  DspPeak  top[DSP_MAX_PEAKS];
  float    fs_set, fs_meas, fs_use;
  int      fft_n, fft_n_wanted;
  int      avg_k;
  float    cap_ms, fft_ms;
  uint32_t clipped;
  uint16_t raw_min, raw_max;
  float    raw_mean;
  uint32_t warn;
  bool     hold;
  bool     cal_busy;       // zero calibration running
  // Recording progress
  bool     rec_on;
  int      rec_i, rec_m;
  uint32_t rec_last_id;    // id of the last finished row (0 = none yet, changes when a row is stored)
  bool     rec_last_pass;
  float    rec_last_err;
};

// Small decimated traces for the website, published together with the Snapshot.
struct Traces {
  int      spec_n;                  // points in spec[] (0 = none)
  float    spec_df;                 // Hz per point; point p is the max-hold of the bins starting at p*spec_df
  int16_t  spec[SPEC_POINTS];       // dB re 1 A, times 10
  int      wave_n;
  float    wave_dt_us;              // time between wave samples
  int16_t  wave[WAVE_POINTS];       // AC-coupled current, mA
};

enum RecResult { REC_OK = 0, REC_BUSY, REC_HOLD, REC_NO_DATA };

void meas_begin();                                         // allocate + start the task (core 1)
bool meas_get(Snapshot& out, Traces* tr = nullptr);        // false until the first result

void      meas_set_hold(bool h);
bool      meas_zero_cal_start();                           // async; false if already running
RecResult meas_record_start(float throttle, float tach, const char* note);
