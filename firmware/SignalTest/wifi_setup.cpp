// wifi_setup.cpp - station connect and the first-time setup hotspot with captive portal.
//
// Captive portal recipe (same as the v1 on-device dashboard): the open AP hands out
// 192.168.4.1 as gateway and DNS, DNSServer answers EVERY name with that address, and
// the probe URLs that Android / Apple / Windows / Firefox request to detect a captive
// network are redirected to the setup page, so the phone offers "sign in to network".
#include "wifi_setup.h"
#include "config.h"
#include "setup_page.h"
#include <Arduino.h>
#include <DNSServer.h>
#include <Preferences.h>
#include <WebServer.h>
#include <WiFi.h>

#if __has_include("secrets.h")
#include "secrets.h"
#endif

static void load_creds(String& ssid, String& pass) {
  Preferences p;
  p.begin("net", true);
  ssid = p.getString("ssid", "");
  pass = p.getString("pass", "");
  p.end();
#ifdef WIFI_SSID
  if (ssid.length() == 0) { ssid = WIFI_SSID; pass = WIFI_PASS; }
#endif
}

bool wifi_has_creds() {
  String s, p;
  load_creds(s, p);
  return s.length() > 0;
}

void wifi_forget() {
  Preferences p;
  p.begin("net", false);
  p.remove("ssid");
  p.remove("pass");
  p.end();
}

bool wifi_connect() {
  String ssid, pass;
  load_creds(ssid, pass);
  if (ssid.length() == 0) return false;
  WiFi.persistent(false);                      // we keep credentials ourselves
  WiFi.mode(WIFI_STA);
  WiFi.setHostname("signaltest");
  WiFi.setAutoReconnect(true);                 // re-join by itself if the router drops us
  WiFi.setSleep(false);                        // modem sleep adds latency and periodic noise on the ADC
  WiFi.begin(ssid.c_str(), pass.c_str());
  Serial.printf("Wi-Fi: joining \"%s\" ", ssid.c_str());
  const uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < STA_TIMEOUT_MS) {
    delay(250);
    Serial.print('.');
  }
  Serial.println();
  if (WiFi.status() != WL_CONNECTED) { Serial.println("Wi-Fi: not connected"); return false; }
  Serial.printf("Wi-Fi: connected, IP %s, RSSI %d dBm\n", WiFi.localIP().toString().c_str(), WiFi.RSSI());
  return true;
}

// ---- Setup hotspot ----------------------------------------------------------------
static WebServer* S = nullptr;
static int        s_pin = 0;
static String     s_nets;       // HTML of the scanned network buttons
static String     s_err;        // message shown above the form
static uint32_t   s_rebootAt = 0;

static String html_escape(const String& in) {
  String o;
  for (size_t i = 0; i < in.length(); i++) {
    char c = in[i];
    if (c == '&') o += "&amp;";
    else if (c == '<') o += "&lt;";
    else if (c == '>') o += "&gt;";
    else if (c == '"') o += "&quot;";
    else if (c == '\'') o += "&#39;";
    else o += c;
  }
  return o;
}

static void scan() {
  s_nets = "";
  int n = WiFi.scanNetworks();
  if (n <= 0) { s_nets = "<p class=\"mut\">No networks found. Type the name above.</p>"; return; }
  for (int i = 0; i < n && i < 20; i++) {
    String name = WiFi.SSID(i);
    if (name.length() == 0) continue;
    s_nets += "<button type=\"button\" class=\"net\" data-ssid=\"" + html_escape(name) + "\">" +
              html_escape(name) + " <span class=\"mut\">(" + String(WiFi.RSSI(i)) + " dBm)</span></button>";
  }
  WiFi.scanDelete();
}

static void send_page() {
  String o;
  o.reserve(3500);
  o += FPSTR(SETUP_HEAD);
  o += "<div class=\"pin\">" + String(s_pin) + "</div>";
  if (s_err.length()) o += "<div class=\"err\">" + html_escape(s_err) + "</div>";
  o += FPSTR(SETUP_FORM_TOP);
  o += s_nets;
  o += FPSTR(SETUP_TAIL);
  S->sendHeader("Cache-Control", "no-store");
  S->send(200, "text/html", o);
}

static void redirect_home() {
  S->sendHeader("Location", String("http://192.168.4.1/"), true);
  S->send(302, "text/plain", "");
}

static void handle_save() {
  String ssid = S->arg("ssid"), pass = S->arg("pass");
  ssid.trim();
  if (ssid.length() < 1 || ssid.length() > 32) { s_err = "Wi-Fi name must be 1 to 32 characters."; send_page(); return; }
  if (pass.length() != 0 && (pass.length() < 8 || pass.length() > 63)) {
    s_err = "A Wi-Fi password has 8 to 63 characters (or leave it empty for an open network).";
    send_page();
    return;
  }
  Preferences p;
  p.begin("net", false);
  p.putString("ssid", ssid);
  p.putString("pass", pass);
  p.end();
  String o = FPSTR(SETUP_HEAD);
  o += "<div class=\"pin\">" + String(s_pin) + "</div><p>Saved <b>" + html_escape(ssid) +
       "</b>. The ESP32 restarts now and joins that network. You can close this page and reconnect your phone to your normal Wi-Fi.</p></body></html>";
  S->send(200, "text/html", o);
  s_rebootAt = millis() + 1500;
}

void wifi_run_setup_portal(int pin) {
  s_pin = pin;
  const bool hadCreds = wifi_has_creds();
  WiFi.persistent(false);
  WiFi.mode(WIFI_AP_STA);                      // STA side is only needed for scanning
  scan();

  const IPAddress ip(192, 168, 4, 1), mask(255, 255, 255, 0);
  WiFi.softAPConfig(ip, ip, mask);
  WiFi.softAP(SETUP_AP_SSID);                  // open network, channel 1
  delay(100);
  WiFi.AP.enableDhcpCaptivePortal();           // DHCP option 114 -> phones show the sign-in prompt

  DNSServer dns;
  dns.setErrorReplyCode(DNSReplyCode::NoError);
  dns.start(53, "*", ip);

  WebServer server(80);
  S = &server;
  server.on("/", HTTP_GET, send_page);
  server.on("/save", HTTP_POST, handle_save);
  server.on("/rescan", HTTP_GET, []() { scan(); redirect_home(); });
  static const char* const probes[] = {
    "/generate_204", "/gen_204",                            // Android
    "/hotspot-detect.html", "/library/test/success.html",   // Apple
    "/connecttest.txt", "/ncsi.txt", "/redirect",           // Windows
    "/canonical.html", "/success.txt"                       // Firefox
  };
  for (const char* p : probes) server.on(p, HTTP_ANY, redirect_home);
  server.onNotFound(redirect_home);
  server.begin();

  Serial.printf("\nSetup hotspot \"%s\" is open. Join it with a phone; the setup page opens by itself\n"
                "(or browse to http://192.168.4.1). PIN: %d\n", SETUP_AP_SSID, pin);

  const uint32_t t0 = millis();
  uint32_t lastPrint = 0;
  for (;;) {
    dns.processNextRequest();
    server.handleClient();
    if (s_rebootAt && (int32_t)(millis() - s_rebootAt) > 0) ESP.restart();
    // Saved Wi-Fi that was only temporarily unreachable (power cut, router still booting):
    // retry by rebooting when nobody is using the hotspot.
    if (hadCreds && WiFi.softAPgetStationNum() == 0 && millis() - t0 > SETUP_AP_RETRY_MS) ESP.restart();
    if (millis() - lastPrint > BANNER_PERIOD_MS) {
      lastPrint = millis();
      Serial.printf("==== SignalTest PIN: %d ====  setup hotspot \"%s\" is waiting for Wi-Fi details\n", pin, SETUP_AP_SSID);
    }
    delay(2);
  }
}
