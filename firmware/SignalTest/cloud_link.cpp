// cloud_link.cpp - see cloud_link.h for the topic layout.
//
// Threads: esp-mqtt runs its own task and calls on_mqtt() there. That handler only
// sets flags and copies incoming messages into a small queue; everything else (command
// execution, publishing) happens in cloud_loop() on the Arduino loop task.
//
// PIN collision logic: a PIN names the topics, so two devices with the same PIN would
// mix their data. After every (re)connect the device subscribes to its own `status`
// topic BEFORE publishing anything. The broker delivers the retained status of whoever
// used that PIN last. If that message says online:true with a different MAC, the PIN is
// taken: generate another one and reconnect on the new topics. We wait
// COLLISION_WINDOW_MS for that message, then announce ourselves. (Two devices that boot
// in the very same second can still collide; the odds are about 1 in 9000.)
#include "cloud_link.h"
#include "commands.h"
#include "config.h"
#include "json_util.h"
#include "measurement.h"
#include "pin_code.h"
#include "settings.h"
#include "test_log.h"
#include "wifi_setup.h"
#include <Arduino.h>
#include <WiFi.h>
#include <math.h>
#include <mqtt_client.h>
#include <string.h>

// ---- state ---------------------------------------------------------------------
static esp_mqtt_client_handle_t s_client = nullptr;
static char s_mac[13];                    // 12 hex digits, no colons
static char s_clientId[32];
static char s_tStatus[40], s_tLive[40], s_tCmd[40], s_tAck[40], s_tLog[40];
static char s_lwt[64];

static volatile bool s_connected = false;
static volatile bool s_justConnected = false;
static volatile bool s_collision = false;
static bool     s_ready = false;
static uint32_t s_checkStart = 0;

// Incoming command queue (producer: mqtt task, consumer: loop task).
static const int QN = 4, QLEN = 704;
static char s_q[QN][QLEN];
static volatile int s_qHead = 0, s_qTail = 0;
// Reassembly buffer for one incoming message (large messages arrive in fragments).
enum RxKind { RX_NONE, RX_CMD, RX_STATUS };
static char   s_rx[QLEN];
static RxKind s_rxKind = RX_NONE;
static bool   s_rxOver = false;

// Outgoing message buffer (loop task only).
static char    s_msg[MSG_BUF_BYTES];
static JsonBuf s_jb;

static uint32_t s_lastLive = 0, s_lastStatus = 0;
static bool     s_statusDirty = false, s_logDirty = false;
static uint32_t s_lastRecId = 0;
static bool     s_lastCalBusy = false;

// ---- helpers ---------------------------------------------------------------------
static void build_topics() {
  const int pin = pin_get();
  snprintf(s_tStatus, sizeof(s_tStatus), TOPIC_ROOT "/%d/status", pin);
  snprintf(s_tLive, sizeof(s_tLive), TOPIC_ROOT "/%d/live", pin);
  snprintf(s_tCmd, sizeof(s_tCmd), TOPIC_ROOT "/%d/cmd", pin);
  snprintf(s_tAck, sizeof(s_tAck), TOPIC_ROOT "/%d/ack", pin);
  snprintf(s_tLog, sizeof(s_tLog), TOPIC_ROOT "/%d/log", pin);
  snprintf(s_lwt, sizeof(s_lwt), "{\"online\":false,\"mac\":\"%s\"}", s_mac);
}

static bool publish(const char* topic, int qos, bool retain) {
  if (!s_connected || s_jb.overflowed()) {
    if (s_jb.overflowed()) Serial.printf("cloud: message for %s too long, dropped\n", topic);
    return false;
  }
  return esp_mqtt_client_publish(s_client, topic, s_jb.c_str(), (int)s_jb.size(), qos, retain ? 1 : 0) >= 0;
}

static RxKind kind_of(const char* topic, int len) {
  if ((int)strlen(s_tCmd) == len && !strncmp(topic, s_tCmd, len)) return RX_CMD;
  if ((int)strlen(s_tStatus) == len && !strncmp(topic, s_tStatus, len)) return RX_STATUS;
  return RX_NONE;
}

// ---- mqtt task callback ------------------------------------------------------------
static void on_message_complete() {
  if (s_rxKind == RX_CMD) {
    int next = (s_qHead + 1) % QN;
    if (next != s_qTail) { memcpy(s_q[s_qHead], s_rx, QLEN); s_qHead = next; }   // full queue: drop
  } else if (s_rxKind == RX_STATUS) {
    char mac[16] = "";
    bool online = false;
    json_get_str(s_rx, "mac", mac, sizeof(mac));
    json_get_bool(s_rx, "online", online);
    if (online && strcmp(mac, s_mac) != 0) s_collision = true;   // somebody else is using this PIN
  }
}

static void on_mqtt(void*, esp_event_base_t, int32_t id, void* data) {
  esp_mqtt_event_handle_t e = (esp_mqtt_event_handle_t)data;
  switch ((esp_mqtt_event_id_t)id) {
    case MQTT_EVENT_CONNECTED:    s_connected = true; s_justConnected = true; break;
    case MQTT_EVENT_DISCONNECTED: s_connected = false; s_ready = false; break;
    case MQTT_EVENT_DATA:
      if (e->current_data_offset == 0) {
        s_rxKind = e->topic ? kind_of(e->topic, e->topic_len) : RX_NONE;
        s_rxOver = e->total_data_len >= QLEN;
        memset(s_rx, 0, sizeof(s_rx));
      }
      if (s_rxKind != RX_NONE && !s_rxOver && e->current_data_offset + e->data_len < QLEN)
        memcpy(s_rx + e->current_data_offset, e->data, e->data_len);
      if (e->current_data_offset + e->data_len >= e->total_data_len && s_rxKind != RX_NONE && !s_rxOver)
        on_message_complete();
      break;
    default: break;
  }
}

// ---- client lifecycle -----------------------------------------------------------------
static void start_client() {
  build_topics();
  snprintf(s_clientId, sizeof(s_clientId), "signaltest-%s", s_mac);
  esp_mqtt_client_config_t cfg;
  memset(&cfg, 0, sizeof(cfg));
  cfg.broker.address.uri = MQTT_URI;
  cfg.credentials.client_id = s_clientId;
  if (MQTT_USER[0]) { cfg.credentials.username = MQTT_USER; cfg.credentials.authentication.password = MQTT_PASS; }
  cfg.session.last_will.topic = s_tStatus;
  cfg.session.last_will.msg = s_lwt;
  cfg.session.last_will.msg_len = (int)strlen(s_lwt);
  cfg.session.last_will.qos = 1;
  cfg.session.last_will.retain = 1;
  cfg.session.keepalive = 30;
  cfg.network.reconnect_timeout_ms = 5000;
  cfg.network.timeout_ms = 8000;
  cfg.buffer.size = 1536;
  cfg.buffer.out_size = 4096;                      // a live message (~3.5 KB) fits without fragmenting
  cfg.outbox.limit = 16384;                       // bounded memory if the link stalls
  s_qHead = 0;                                    // empty the command queue before the new client can fill it
  s_qTail = 0;
  s_client = esp_mqtt_client_init(&cfg);
  esp_mqtt_client_register_event(s_client, MQTT_EVENT_ANY, on_mqtt, nullptr);
  esp_mqtt_client_start(s_client);
  s_ready = false;
}

static void stop_client() {
  if (!s_client) return;
  esp_mqtt_client_stop(s_client);
  esp_mqtt_client_destroy(s_client);
  s_client = nullptr;
  s_connected = false;
  s_ready = false;
}

// Tell watchers this PIN is gone: offline status (so an open page says so), then clear the retained copy.
static void retire_pin_topics() {
  if (!s_connected) return;
  s_jb.clear();
  s_jb.open('{'); s_jb.kv_b("online", false); s_jb.kv_s("mac", s_mac); s_jb.close('}');
  publish(s_tStatus, 1, true);
  delay(150);
  esp_mqtt_client_publish(s_client, s_tStatus, "", 0, 1, 1);   // empty retained payload deletes the retained status
  delay(100);
}

void cloud_begin() {
  uint8_t m[6];
  WiFi.macAddress(m);
  snprintf(s_mac, sizeof(s_mac), "%02X%02X%02X%02X%02X%02X", m[0], m[1], m[2], m[3], m[4], m[5]);
  s_jb.init(s_msg, sizeof(s_msg));
  start_client();
}

bool cloud_connected() { return s_connected; }
bool cloud_ready() { return s_ready; }

// ---- outgoing messages -----------------------------------------------------------------
static void publish_status(bool online = true) {
  Settings st; settings_get(st);
  s_jb.clear();
  s_jb.open('{');
  s_jb.kv_b("online", online);
  s_jb.kv_s("mac", s_mac);
  s_jb.kv_s("fw", FW_VERSION);
  s_jb.kv_s("ip", WiFi.localIP().toString().c_str());
  s_jb.kv_i("rssi", WiFi.RSSI());
  s_jb.kv_i("uptime", (long)(millis() / 1000));
  s_jb.kv_i("pin", pin_get());
  s_jb.kv_i("heap", (long)ESP.getFreeHeap());
  s_jb.key("settings");
  settings_to_json(s_jb, st);
  s_jb.key("derived");
  s_jb.open('{');
  s_jb.kv_f("ratio", settings_ratio(st), 4);
  s_jb.kv_f("mv_per_a", settings_mv_per_a_pin(st), 3);
  s_jb.kv_f("fc_hz", settings_fc(st), 1);
  s_jb.close('}');
  s_jb.close('}');
  publish(s_tStatus, 1, true);
  s_lastStatus = millis();
  s_statusDirty = false;
}

static void publish_ack(const CmdOutcome& o, int newPin) {
  s_jb.clear();
  s_jb.open('{');
  s_jb.kv_s("id", o.id);
  s_jb.kv_s("op", o.op);
  s_jb.kv_b("ok", o.ok);
  s_jb.kv_s("msg", o.msg);
  if (newPin) s_jb.kv_i("pin", newPin);
  s_jb.close('}');
  publish(s_tAck, 1, false);
}

// The whole log in chunks of LOG_CHUNK_ROWS so each MQTT message stays small. The website
// rebuilds the table: start==0 begins a new table, later chunks append.
static void publish_log() {
  const int total = test_log_count();
  int start = 0;
  do {
    s_jb.clear();
    s_jb.open('{');
    s_jb.kv_i("total", total);
    s_jb.kv_i("start", start);
    s_jb.key("rows");
    s_jb.open('[');
    int n = test_log_rows_json(s_jb, start, LOG_CHUNK_ROWS);
    s_jb.close(']');
    s_jb.close('}');
    publish(s_tLog, 1, false);
    if (n == 0) break;
    start += n;
  } while (start < total);
  s_logDirty = false;
}

static const char* const WARN_NAMES[] = {"clip", "fs", "low", "noi", "alloc", "adc"};

static void publish_live(const Snapshot& sn, const Traces& tr) {
  s_jb.clear();
  s_jb.open('{');
  s_jb.kv_i("seq", sn.seq);
  s_jb.kv_i("age_ms", (long)(millis() - sn.t_ms));      // how old this measurement is on the device
  s_jb.kv_i("up_ms", (long)millis());
  s_jb.kv_f("i_dc", sn.i_dc, 3);
  s_jb.kv_f("i_rms", sn.rms, 4);
  s_jb.kv_f("i_pp", sn.pp, 3);
  s_jb.kv_f("pin_mv", sn.mean_mv, 1);
  s_jb.kv_f("raw_mean", sn.raw_mean, 1);
  s_jb.kv_i("raw_min", sn.raw_min);
  s_jb.kv_i("raw_max", sn.raw_max);
  s_jb.kv_b("found", sn.pk_found);
  s_jb.kv_f("peak_hz", sn.pk_hz, 2);
  s_jb.kv_f("rpm", sn.rpm, 1);
  s_jb.kv_f("snr_db", sn.snr_db, 1);
  s_jb.kv_f("floor_db", 20.0 * log10((sn.floor_amp > 1e-9f) ? sn.floor_amp : 1e-9f), 1);
  s_jb.key("top");
  s_jb.open('[');
  for (int i = 0; i < sn.npeaks; i++) {
    s_jb.open('{');
    s_jb.kv_f("hz", sn.top[i].hz, 1);
    s_jb.kv_f("db", sn.top[i].db, 1);
    s_jb.kv_f("ma", sn.top[i].amp * 1000.0f, 1);
    s_jb.kv_f("rpm", sn.top[i].rpm, 0);
    s_jb.close('}');
  }
  s_jb.close(']');
  s_jb.kv_f("fs_set", sn.fs_set, 0);
  s_jb.kv_f("fs_meas", sn.fs_meas, 0);
  s_jb.kv_i("fft_n", sn.fft_n);
  s_jb.kv_f("capture_ms", sn.cap_ms, 1);
  s_jb.kv_f("fft_ms", sn.fft_ms, 1);
  s_jb.kv_i("heap", (long)ESP.getFreeHeap());
  s_jb.kv_i("clip", (long)sn.clipped);
  s_jb.key("warnings");
  s_jb.open('[');
  for (int b = 0; b < 6; b++) if (sn.warn & (1u << b)) { s_jb.str(WARN_NAMES[b]); }
  s_jb.close(']');
  s_jb.kv_b("hold", sn.hold);
  s_jb.kv_b("cal_busy", sn.cal_busy);
  s_jb.key("rec");
  s_jb.open('{');
  s_jb.kv_b("active", sn.rec_on);
  s_jb.kv_i("i", sn.rec_i);
  s_jb.kv_i("n", sn.rec_m);
  s_jb.kv_i("last_id", (long)sn.rec_last_id);
  s_jb.kv_b("last_pass", sn.rec_last_pass);
  s_jb.kv_f("last_err", sn.rec_last_err, 2);
  s_jb.close('}');
  s_jb.key("spectrum");
  s_jb.open('{');
  s_jb.kv_f("df", tr.spec_df, 3);
  s_jb.kv_i("n", tr.spec_n);
  s_jb.key("db10");
  s_jb.open('[');
  for (int i = 0; i < tr.spec_n; i++) s_jb.el_i(tr.spec[i]);
  s_jb.close(']');
  s_jb.close('}');
  s_jb.key("wave");
  s_jb.open('{');
  s_jb.kv_f("dt_us", tr.wave_dt_us, 2);
  s_jb.key("ma");
  s_jb.open('[');
  for (int i = 0; i < tr.wave_n; i++) s_jb.el_i(tr.wave[i]);
  s_jb.close(']');
  s_jb.close('}');
  s_jb.close('}');
  publish(s_tLive, 0, false);
}

// ---- main loop ----------------------------------------------------------------------------
static void switch_pin() {
  retire_pin_topics();
  stop_client();
  s_collision = false;
  start_client();
}

static void handle_commands() {
  while (s_qTail != s_qHead) {
    CmdOutcome o;
    cmd_execute(s_q[s_qTail], o);
    s_qTail = (s_qTail + 1) % QN;
    int newPin = 0;
    if (o.new_pin) {
      newPin = pin_regenerate();
      snprintf(o.msg, sizeof(o.msg), "new PIN %d", newPin);
    }
    publish_ack(o, newPin);
    if (o.status_dirty) s_statusDirty = true;
    if (o.log_dirty) s_logDirty = true;
    if (o.new_pin) { delay(200); switch_pin(); return; }     // old topics are retired, queue is reset
    if (o.wifi_reset || o.reboot) {
      if (o.wifi_reset) wifi_forget();
      retire_pin_topics();                         // clean offline status; the LWT only fires on a crash
      delay(300);
      ESP.restart();
    }
  }
}

void cloud_loop() {
  if (!s_client) return;
  const uint32_t now = millis();

  if (s_justConnected) {
    s_justConnected = false;
    s_collision = false;
    s_checkStart = now;
    s_ready = false;
    esp_mqtt_client_subscribe(s_client, s_tStatus, 1);   // retained status of whoever owns the PIN
    esp_mqtt_client_subscribe(s_client, s_tCmd, 1);
  }
  if (!s_connected) return;

  if (!s_ready) {
    if (now - s_checkStart < COLLISION_WINDOW_MS) return;
    if (s_collision) {                             // PIN taken by another device: pick a new one
      Serial.printf("PIN %d is already used by another device, choosing a new one\n", pin_get());
      pin_regenerate();
      switch_pin();
      return;
    }
    s_ready = true;
    publish_status();
    s_logDirty = true;
    Serial.printf("MQTT: online as PIN %d\n", pin_get());
  }

  handle_commands();

  Settings st; settings_get(st);
  if (now - s_lastLive >= 1000u / st.pub_hz) {
    s_lastLive = now;
    Snapshot sn;
    static Traces tr;                              // 1 KB, kept off the stack
    if (meas_get(sn, &tr)) {
      if (s_lastCalBusy && !sn.cal_busy) s_statusDirty = true;       // zero calibration finished
      s_lastCalBusy = sn.cal_busy;
      if (sn.rec_last_id != s_lastRecId) { s_lastRecId = sn.rec_last_id; s_logDirty = true; }
      publish_live(sn, tr);
    }
  }
  if (s_statusDirty || now - s_lastStatus >= STATUS_PERIOD_MS) publish_status();
  if (s_logDirty) publish_log();
}
