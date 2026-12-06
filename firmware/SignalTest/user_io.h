// user_io.h - everything the person at the bench sees on the board itself:
// Serial Monitor output (PIN banner, 1 Hz measurement line), the LED and the BOOT button.
#pragma once

void user_io_begin();
void user_io_loop();      // call from loop()
