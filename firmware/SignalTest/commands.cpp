#include "commands.h"
#include "json_util.h"
#include "measurement.h"
#include "settings.h"
#include "test_log.h"
#include <Arduino.h>
#include <math.h>
#include <string.h>

static void fail(CmdOutcome& o, const char* m) { o.ok = false; snprintf(o.msg, sizeof(o.msg), "%s", m); }
static void done(CmdOutcome& o, const char* m) { o.ok = true; snprintf(o.msg, sizeof(o.msg), "%s", m); }

// gain: the user runs a steady load of known current; new_gain = known / (current the
// firmware would show with gain = 1), so I_shown = known afterwards.
static void op_gain(const char* json, CmdOutcome& o) {
  double amps;
  if (!json_get_num(json, "amps", amps) || amps < 0.5 || amps > 100) { fail(o, "enter the known current, 0.5 to 100 A"); return; }
  Snapshot sn;
  if (!meas_get(sn)) { fail(o, "no measurement yet"); return; }
  Settings s; settings_get(s);
  const float raw_a = (sn.mean_mv - s.zero_mv) / settings_mv_per_a_pin(s);
  if (raw_a < 0.3f) { fail(o, "measured current too small: run the load at the known current first"); return; }
  const float g = (float)amps / raw_a;
  if (g < 0.5f || g > 2.0f) { fail(o, "gain would be outside 0.5 to 2.0: check zero calibration and sensor type"); return; }
  s.gain = g;
  settings_set(s);
  o.status_dirty = true;
  done(o, "gain trim saved");
}

static void op_record(const char* json, CmdOutcome& o) {
  double thr, tach = 0;
  if (!json_get_num(json, "throttle", thr) || thr < 0 || thr > 100) { fail(o, "throttle must be a number from 0 to 100 %"); return; }
  if (json_has(json, "tach") && (!json_get_num(json, "tach", tach) || tach < 0 || tach > 100000)) {
    fail(o, "tach rpm must be a number from 0 to 100000"); return;
  }
  char note[64] = "";
  json_get_str(json, "note", note, sizeof(note));
  switch (meas_record_start((float)thr, (float)tach, note)) {
    case REC_OK:   done(o, "recording"); break;
    case REC_BUSY: fail(o, "already recording"); break;
    case REC_HOLD: fail(o, "release Hold first"); break;
    default:       fail(o, "no data yet");
  }
}

void cmd_execute(const char* json, CmdOutcome& o) {
  memset(&o, 0, sizeof(o));
  json_get_str(json, "id", o.id, sizeof(o.id));
  if (!json_get_str(json, "op", o.op, sizeof(o.op))) { fail(o, "missing op"); return; }

  if (!strcmp(o.op, "settings")) {
    Settings s; settings_get(s);
    const char* err = "";
    int n = settings_from_json(json, s, err);
    if (*err) { fail(o, err); return; }
    if (n == 0) { fail(o, "no settings fields given"); return; }
    settings_set(s);                              // clamps and saves
    o.status_dirty = true;
    done(o, "saved");
  } else if (!strcmp(o.op, "zero")) {
    if (meas_zero_cal_start()) done(o, "measuring zero, about 2 s"); else fail(o, "zero calibration already running");
  } else if (!strcmp(o.op, "gain")) {
    op_gain(json, o);
  } else if (!strcmp(o.op, "hold")) {
    bool on;
    if (!json_get_bool(json, "on", on)) { fail(o, "hold needs on:true/false"); return; }
    meas_set_hold(on);
    done(o, on ? "held" : "released");
  } else if (!strcmp(o.op, "record")) {
    op_record(json, o);
  } else if (!strcmp(o.op, "log_get")) {
    o.log_dirty = true; done(o, "log requested");
  } else if (!strcmp(o.op, "log_undo")) {
    if (test_log_undo()) { o.log_dirty = true; done(o, "last row deleted"); } else fail(o, "nothing to delete");
  } else if (!strcmp(o.op, "log_clear")) {
    if (test_log_clear()) { o.log_dirty = true; done(o, "log cleared"); } else fail(o, "clear failed");
  } else if (!strcmp(o.op, "defaults")) {
    settings_reset();
    o.status_dirty = true;
    done(o, "defaults restored (zero offset must be measured again)");
  } else if (!strcmp(o.op, "new_pin")) {
    o.new_pin = true; done(o, "new PIN will appear on the Serial Monitor");
  } else if (!strcmp(o.op, "wifi_reset")) {
    o.wifi_reset = true; done(o, "Wi-Fi forgotten, restarting into setup hotspot");
  } else if (!strcmp(o.op, "reboot")) {
    o.reboot = true; done(o, "restarting");
  } else {
    fail(o, "unknown op");
  }
}
