#include "pin_code.h"
#include "config.h"
#include <Arduino.h>
#include <Preferences.h>
#include <esp_random.h>

static int s_pin = 0;

static int random_pin() {
  // esp_random() is a hardware RNG (true random when Wi-Fi is on).
  return PIN_MIN + (int)(esp_random() % (uint32_t)(PIN_MAX - PIN_MIN + 1));
}

static void save() {
  Preferences p;
  p.begin("net", false);
  p.putUShort("pin", (uint16_t)s_pin);
  p.end();
}

void pin_begin() {
  Preferences p;
  p.begin("net", true);
  s_pin = p.getUShort("pin", 0);
  p.end();
  if (s_pin < PIN_MIN || s_pin > PIN_MAX) { s_pin = random_pin(); save(); }
}

int pin_get() { return s_pin; }

int pin_regenerate() {
  int old = s_pin;
  do { s_pin = random_pin(); } while (s_pin == old);
  save();
  return s_pin;
}
