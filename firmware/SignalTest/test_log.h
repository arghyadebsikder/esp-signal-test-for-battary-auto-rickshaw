// test_log.h - the test-matrix log: a CSV file on LittleFS (survives reboots).
#pragma once
#include <stdint.h>
#include <stddef.h>
class JsonBuf;

struct LogRow {
  uint32_t id;           // assigned by test_log_append
  uint32_t uptime_s;
  float throttle, tach, fft_rpm, rpm_std, peak_hz, err_pct, snr, idc, rms;
  bool  has_err;         // false if no tach rpm was given (error column left empty)
  bool  pass;
  char  note[64];
};

bool     test_log_begin();                   // mount LittleFS (formats on first use)
uint32_t test_log_append(const LogRow& r);   // returns the new id, 0 on failure
bool     test_log_undo();                    // delete the last row
bool     test_log_clear();
size_t   test_log_size();
// Number of data rows in the file.
int      test_log_count();
// Appends rows [start, start+max) to `out` as a JSON array of objects (the caller has
// already written the key). Row fields: id,up,thr,tach,rpm,std,hz,err,snr,idc,rms,pass,note
// (tach / err are null when no tach rpm was entered). Returns the number of rows written.
int      test_log_rows_json(JsonBuf& out, int start, int max);
