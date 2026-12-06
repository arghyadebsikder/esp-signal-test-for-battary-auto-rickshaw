#include "user_io.h"
#include "cloud_link.h"
#include "config.h"
#include "measurement.h"
#include "pin_code.h"
#include "wifi_setup.h"
#include <Arduino.h>
#include <WiFi.h>

static uint32_t s_lastLine = 0, s_lastBanner = 0, s_btnDown = 0, s_wifiLost = 0;

void user_io_begin() {
  pinMode(STATUS_LED_GPIO, OUTPUT);
  pinMode(SETUP_BTN_GPIO, INPUT_PULLUP);
}

static void banner() {
  Serial.printf("==== SignalTest PIN: %d ====  open %s  (Wi-Fi %s, broker %s, free heap %u)\n", pin_get(), SITE_URL,
                WiFi.status() == WL_CONNECTED ? "OK" : "DOWN",
                cloud_ready() ? "OK" : (cloud_connected() ? "checking PIN" : "DOWN"),
                (unsigned)ESP.getFreeHeap());
}

void user_io_loop() {
  const uint32_t now = millis();

  // LED: solid = online, fast blink = Wi-Fi up but no broker, slow blink = no Wi-Fi.
  bool led;
  if (cloud_ready()) led = true;
  else if (WiFi.status() == WL_CONNECTED) led = (now / 150) & 1;
  else led = (now / 700) & 1;
  digitalWrite(STATUS_LED_GPIO, led);

  // BOOT held >= 3 s: forget Wi-Fi and restart into the setup hotspot.
  if (digitalRead(SETUP_BTN_GPIO) == LOW) {
    if (!s_btnDown) s_btnDown = now;
    if (now - s_btnDown >= BOOT_HOLD_MS) {
      Serial.println("BOOT held: forgetting Wi-Fi, restarting into setup mode");
      wifi_forget();
      delay(200);
      ESP.restart();
    }
  } else {
    s_btnDown = 0;
  }

  // Wi-Fi watchdog: setAutoReconnect usually handles drops; kick it if we stay offline.
  if (WiFi.status() == WL_CONNECTED) s_wifiLost = 0;
  else if (!s_wifiLost) s_wifiLost = now;
  else if (now - s_wifiLost > 30000) { WiFi.reconnect(); s_wifiLost = now; }

  if (now - s_lastBanner >= BANNER_PERIOD_MS) { s_lastBanner = now; banner(); }

  // One compact line per second so the rig also works with the Serial Monitor alone.
  if (now - s_lastLine >= 1000) {
    s_lastLine = now;
    Snapshot sn;
    if (meas_get(sn))
      Serial.printf("I=%.2f A  f=%.1f Hz  rpm=%.0f  SNR=%.1f dB%s\n", sn.i_dc, sn.pk_hz, sn.rpm, sn.snr_db,
                    sn.warn ? "  (warnings)" : "");
  }
}
