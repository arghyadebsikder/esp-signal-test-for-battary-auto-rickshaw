// pin_code.h - the 4-digit PIN that names this device on the website.
// Stored in NVS so it survives reboots. Collision handling (two devices with the
// same PIN) is done by cloud_link.cpp, which calls pin_regenerate() when needed.
#pragma once

void pin_begin();            // load from NVS, or create one on first boot
int  pin_get();              // 1000..9999
int  pin_regenerate();       // new random PIN, saved; returns it
