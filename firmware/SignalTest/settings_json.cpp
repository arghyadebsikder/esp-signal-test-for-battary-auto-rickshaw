// settings_json.cpp - Settings <-> JSON for the MQTT 'status' topic and 'settings' command.
// Field names are short on purpose; the website uses the same ones (docs/app.js).
#include "settings.h"
#include "json_util.h"
#include <math.h>

void settings_to_json(JsonBuf& o, const Settings& s) {
  o.open('{');
  o.kv_f("sens", s.sens, 2);
  o.kv_f("r1k", s.r1k, 3);
  o.kv_f("r2k", s.r2k, 3);
  o.kv_f("r3k", s.r3k, 3);
  o.kv_f("c1nf", s.c1nf, 2);
  o.kv_f("zero", s.zero_mv, 2);
  o.kv_f("gain", s.gain, 4);
  o.kv_i("pp", s.pole_pairs);
  o.kv_i("k", s.comm_k);
  o.kv_i("fs", s.fs);
  o.kv_i("n", s.fft_n);
  o.kv_i("fmin", s.fmin);
  o.kv_i("fmax", s.fmax);
  o.kv_i("avg", s.avg);
  o.kv_i("comp", s.comp);
  o.kv_f("errlim", s.err_limit, 2);
  o.kv_f("snrlim", s.snr_limit, 1);
  o.kv_i("caps", s.captures);
  o.kv_i("rate", s.pub_hz);
  o.close('}');
}


int settings_from_json(const char* json, Settings& s, const char*& err) {
  err = "";
  int found = 0;
  double v;
  // A key that exists but is not a number is an error (not silently ignored).
  #define NUM(key, assign) \
    if (json_has(json, key)) { \
      if (json_get_num(json, key, v)) { assign; found++; } \
      else { err = "field '" key "' must be a number"; return found; } \
    }
  NUM("sens", s.sens = (float)v)
  NUM("r1k", s.r1k = (float)v)
  NUM("r2k", s.r2k = (float)v)
  NUM("r3k", s.r3k = (float)v)
  NUM("c1nf", s.c1nf = (float)v)
  NUM("zero", s.zero_mv = (float)v)
  NUM("gain", s.gain = (float)v)
  NUM("pp", s.pole_pairs = (uint8_t)fmin(fmax(v, 0), 255))
  NUM("k", s.comm_k = (uint8_t)fmin(fmax(v, 0), 255))
  NUM("fs", s.fs = (uint32_t)fmin(fmax(v, 0), 1e6))
  NUM("n", s.fft_n = (uint16_t)fmin(fmax(v, 0), 65535))
  NUM("fmin", s.fmin = (uint16_t)fmin(fmax(v, 0), 65535))
  NUM("fmax", s.fmax = (uint16_t)fmin(fmax(v, 0), 65535))
  NUM("avg", s.avg = (uint8_t)fmin(fmax(v, 0), 255))
  NUM("comp", s.comp = v != 0)
  NUM("errlim", s.err_limit = (float)v)
  NUM("snrlim", s.snr_limit = (float)v)
  NUM("caps", s.captures = (uint8_t)fmin(fmax(v, 0), 255))
  NUM("rate", s.pub_hz = (uint8_t)fmin(fmax(v, 0), 255))
  #undef NUM
  return found;
}
