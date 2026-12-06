// setup_page.h - the Wi-Fi setup page served by the SignalTest-Setup hotspot.
// Raw-string delimiter is SETUPPAGE; that word must never appear inside the HTML.
#pragma once
#include <Arduino.h>

static const char SETUP_HEAD[] PROGMEM = R"SETUPPAGE(<!doctype html>
<html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>SignalTest Wi-Fi setup</title>
<style>
body{font-family:system-ui,sans-serif;background:#101418;color:#e8edf2;margin:0;padding:16px;max-width:480px;margin:auto}
h1{font-size:22px} .pin{font-size:44px;letter-spacing:8px;font-weight:700;color:#ffb74d;text-align:center;margin:8px 0}
label{display:block;margin:12px 0 4px;font-size:14px;color:#9fb0c0}
input{width:100%;box-sizing:border-box;padding:14px;font-size:17px;border-radius:10px;border:1px solid #34414d;background:#1b222a;color:#e8edf2}
button{padding:14px 18px;font-size:17px;border-radius:10px;border:1px solid #34414d;background:#1b222a;color:#e8edf2;margin:4px 4px 4px 0}
button.go{background:#2e7d32;border-color:#2e7d32;width:100%;margin-top:16px;font-weight:700}
.net{display:block;width:100%;text-align:left}
.err{background:#5a1f1f;border-radius:8px;padding:10px;margin:10px 0}
.mut{color:#9fb0c0;font-size:14px} a{color:#64b5f6}
</style></head><body>
<h1>SignalTest Wi-Fi setup</h1>
<div class="mut">Device PIN (type it on the website):</div>
)SETUPPAGE";

static const char SETUP_FORM_TOP[] PROGMEM = R"SETUPPAGE(
<form method="post" action="/save" autocomplete="off">
<label for="s">Wi-Fi name (SSID)</label>
<input id="s" name="ssid" maxlength="32" required>
<label for="p">Password (leave empty for an open network)</label>
<input id="p" name="pass" type="password" maxlength="63">
<button class="go" type="submit">Save and connect</button>
</form>
<h2 style="font-size:17px;margin-top:22px">Networks found</h2>
)SETUPPAGE";

static const char SETUP_TAIL[] PROGMEM = R"SETUPPAGE(
<p><a href="/rescan">Scan again</a></p>
<p class="mut">Only 2.4 GHz networks are listed. After saving, the ESP32 restarts and joins your Wi-Fi.
If it cannot connect, this hotspot comes back.</p>
<script>
document.querySelectorAll('.net').forEach(function(b){
  b.addEventListener('click',function(){document.getElementById('s').value=b.getAttribute('data-ssid');document.getElementById('p').focus();});
});
</script></body></html>
)SETUPPAGE";
