// wifi_setup.h - join the user's Wi-Fi, or fall back to the "SignalTest-Setup" hotspot.
#pragma once

// Credentials: saved in NVS (from the setup page) first, else secrets.h if present.
bool wifi_has_creds();
// Try to join (blocks up to STA_TIMEOUT_MS, prints progress on Serial). true = online.
bool wifi_connect();
// Open hotspot + captive portal with a page to pick a network. Does not return:
// it reboots after the credentials were saved (or after a retry timeout when old
// credentials exist but the router was unreachable).
void wifi_run_setup_portal(int pin);
// Forget the saved credentials (BOOT long-press / 'wifi_reset' command).
void wifi_forget();
