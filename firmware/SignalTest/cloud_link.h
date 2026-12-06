// cloud_link.h - MQTT link to the website (esp-mqtt client bundled with Arduino-ESP32).
//
// Topic layout, prefix  rkbsig/v1/<PIN>/  (PIN = 4 digits, see pin_code.h):
//   status  dev -> web  retained  online flag, identity, settings, derived values; LWT = {"online":false}
//   live    dev -> web  ~3 Hz     one measurement snapshot with spectrum + waveform
//   cmd     web -> dev            {"id","op",...}  see commands.h
//   ack     dev -> web            {"id","op","ok","msg"}
//   log     dev -> web            {"total","start","rows":[...]} chunks of the test log
#pragma once

void cloud_begin();          // call once Wi-Fi is up (PIN must be loaded)
void cloud_loop();           // call from loop(): handles commands and publishes
bool cloud_connected();      // TCP/MQTT session to the broker is up
bool cloud_ready();          // connected AND the PIN passed the collision check
