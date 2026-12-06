// SignalTest Online - ESP32 ripple-frequency / rpm monitor with an internet dashboard.
// This file only wires the modules together; see CLAUDE.md for the layout and README.md
// for flashing. Boot order: settings -> PIN -> log -> Wi-Fi (or setup hotspot) -> MQTT -> DSP.
// MQTT starts before the DSP task so the FFT buffers are sized from the heap that is really left.
#include "cloud_link.h"
#include "config.h"
#include "measurement.h"
#include "pin_code.h"
#include "settings.h"
#include "test_log.h"
#include "user_io.h"
#include "wifi_setup.h"

void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.printf("\nSignalTest %s starting\n", FW_VERSION);
  user_io_begin();
  settings_begin();
  pin_begin();
  if (!test_log_begin()) Serial.println("LittleFS mount failed (test log disabled)");

  if (!wifi_connect()) wifi_run_setup_portal(pin_get());   // never returns

  cloud_begin();
  delay(200);                    // let the MQTT client allocate its buffers first
  Serial.printf("Free heap before DSP: %u bytes\n", (unsigned)ESP.getFreeHeap());
  meas_begin();
}

void loop() {
  cloud_loop();
  user_io_loop();
  delay(2);
}
