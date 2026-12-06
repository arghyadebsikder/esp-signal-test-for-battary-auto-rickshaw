#include "test_log.h"
#include "config.h"
#include "json_util.h"
#include <Arduino.h>
#include <LittleFS.h>

static const char* HEADER =
  "id,uptime_s,throttle_pct,tach_rpm,fft_rpm,fft_rpm_std,peak_hz,error_pct,snr_db,i_dc_a,i_ripple_rms_a,pass,note\n";
static const char* TMP_PATH = "/log.tmp";

size_t test_log_size() {
  File f = LittleFS.open(LOG_PATH, "r");
  if (!f) return 0;
  size_t s = f.size();
  f.close();
  return s;
}

static SemaphoreHandle_t s_mtx;     // the DSP task appends while the web task reads/edits
static uint32_t s_lastId = 0;

// Find the highest id by reading the first column of every line.
static uint32_t scan_last_id() {
  File f = LittleFS.open(LOG_PATH, "r");
  if (!f) return 0;
  uint32_t last = 0;
  f.readStringUntil('\n');            // header
  while (f.available()) {
    String line = f.readStringUntil('\n');
    if (line.length() > 0) last = (uint32_t)line.toInt();
  }
  f.close();
  return last;
}

bool test_log_begin() {
  s_mtx = xSemaphoreCreateMutex();
  if (!LittleFS.begin(true)) return false;     // true = format if mounting fails
  s_lastId = scan_last_id();
  return true;
}

// Write a note as a quoted CSV field: no line breaks, quotes doubled.
static void append_quoted(String& out, const char* s) {
  out += '"';
  for (; *s; s++) {
    char c = *s;
    if (c == '\r' || c == '\n' || c == '\t') c = ' ';
    if (c == '"') out += '"';
    out += c;
  }
  out += '"';
}

uint32_t test_log_append(const LogRow& r) {
  uint32_t id = 0;
  xSemaphoreTake(s_mtx, portMAX_DELAY);
  size_t freeB = LittleFS.totalBytes() - LittleFS.usedBytes();
  bool exists = LittleFS.exists(LOG_PATH);
  if (freeB > 8192 && (!exists || test_log_size() < LOG_MAX_BYTES)) {
    File f = LittleFS.open(LOG_PATH, "a");
    if (f) {
      if (!exists || f.size() == 0) f.print(HEADER);
      char b[220];
      id = s_lastId + 1;
      if (r.has_err)
        snprintf(b, sizeof(b), "%lu,%lu,%.1f,%.1f,%.1f,%.1f,%.1f,%.2f,%.1f,%.3f,%.4f,%d,",
                 (unsigned long)id, (unsigned long)r.uptime_s, r.throttle, r.tach, r.fft_rpm, r.rpm_std,
                 r.peak_hz, r.err_pct, r.snr, r.idc, r.rms, r.pass ? 1 : 0);
      else
        snprintf(b, sizeof(b), "%lu,%lu,%.1f,,%.1f,%.1f,%.1f,,%.1f,%.3f,%.4f,%d,",
                 (unsigned long)id, (unsigned long)r.uptime_s, r.throttle, r.fft_rpm, r.rpm_std,
                 r.peak_hz, r.snr, r.idc, r.rms, 0);
      String line(b);
      append_quoted(line, r.note);
      line += '\n';
      if (f.print(line) == line.length()) s_lastId = id; else id = 0;
      f.close();
    }
  }
  xSemaphoreGive(s_mtx);
  return id;
}

bool test_log_undo() {
  bool ok = false;
  xSemaphoreTake(s_mtx, portMAX_DELAY);
  File f = LittleFS.open(LOG_PATH, "r");
  if (f) {
    // Find where the last non-empty line starts.
    size_t lastStart = 0, pos = 0;
    int lines = 0;
    while (f.available()) {
      String line = f.readStringUntil('\n');
      size_t len = line.length() + 1;
      if (line.length() > 0) { if (lines > 0) lastStart = pos; lines++; }
      pos += len;
    }
    if (lines > 1) {                     // line 0 is the header
      f.seek(0);
      File t = LittleFS.open(TMP_PATH, "w");
      if (t) {
        uint8_t buf[256];
        size_t left = lastStart;
        while (left > 0) {
          size_t n = f.read(buf, left < sizeof(buf) ? left : sizeof(buf));
          if (n == 0) break;
          t.write(buf, n);
          left -= n;
        }
        t.close();
        f.close();
        LittleFS.remove(LOG_PATH);
        ok = LittleFS.rename(TMP_PATH, LOG_PATH) && left == 0;
        s_lastId = scan_last_id();
        xSemaphoreGive(s_mtx);
        return ok;
      }
    }
    f.close();
  }
  xSemaphoreGive(s_mtx);
  return ok;
}

bool test_log_clear() {
  xSemaphoreTake(s_mtx, portMAX_DELAY);
  bool ok = !LittleFS.exists(LOG_PATH) || LittleFS.remove(LOG_PATH);
  s_lastId = 0;
  xSemaphoreGive(s_mtx);
  return ok;
}


int test_log_count() {
  int rows = 0;
  xSemaphoreTake(s_mtx, portMAX_DELAY);
  File f = LittleFS.open(LOG_PATH, "r");
  if (f) {
    f.readStringUntil('\n');
    while (f.available()) if (f.readStringUntil('\n').length() > 0) rows++;
    f.close();
  }
  xSemaphoreGive(s_mtx);
  return rows;
}

// Row line -> JSON object. The first 12 fields are numbers without commas or quotes;
// the 13th is the note, quoted with "" for an embedded quote (see append_quoted).
static void row_to_json(JsonBuf& o, const String& line) {
  static const char* const names[12] = {"id", "up", "thr", "tach", "rpm", "std", "hz", "err", "snr", "idc", "rms", "pass"};
  o.open('{');
  int pos = 0;
  for (int i = 0; i < 12; i++) {
    int e = line.indexOf(',', pos);
    if (e < 0) e = line.length();
    String f = line.substring(pos, e);
    o.key(names[i]);
    if (f.length() == 0) o.raw("null");
    else if (i == 11) o.raw(f.toInt() ? "true" : "false");
    else o.raw(f.c_str());                       // already a plain number
    pos = e + 1;
  }
  String note = pos < (int)line.length() ? line.substring(pos) : String();
  note.trim();
  if (note.length() >= 2 && note[0] == '"') note = note.substring(1, note.length() - 1);
  note.replace("\"\"", "\"");
  o.key("note");
  o.str(note.c_str());
  o.close('}');
}

int test_log_rows_json(JsonBuf& out, int start, int max) {
  int written = 0;
  xSemaphoreTake(s_mtx, portMAX_DELAY);
  File f = LittleFS.open(LOG_PATH, "r");
  if (f) {
    f.readStringUntil('\n');                    // header
    int idx = 0;
    while (f.available() && written < max) {
      String line = f.readStringUntil('\n');
      if (line.length() == 0) continue;
      if (idx++ < start) continue;
      row_to_json(out, line);
      written++;
    }
    f.close();
  }
  xSemaphoreGive(s_mtx);
  return written;
}
