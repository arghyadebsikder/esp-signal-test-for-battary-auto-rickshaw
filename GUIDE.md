# SignalTest Online: full operating guide

What you want to do: prove that the **ripple in the battery current follows the motor speed**, using only the battery wires.
This system does it on the bench: an ACS712 current sensor feeds an ESP32, the ESP32 finds the ripple frequency (FFT),
converts it to rpm (`rpm = f x 60 / 42`) and sends it live to a website. You compare it with a laser tachometer.
**Pass = error under 3 % at every throttle step and the peak at least 10 dB above the noise floor.**

Wiring diagram: [hardware/bench-poc-circuit-diagram.pdf](hardware/bench-poc-circuit-diagram.pdf).
Flashing details and troubleshooting tables are in [README.md](README.md); this guide is the start-to-finish walkthrough.

Live site: <https://arghyadebsikder.github.io/esp-signal-test-for-battary-auto-rickshaw/>
(also served on your custom domain, `http://espsignaltester.arghya.online/`, once its HTTPS certificate is ready).

---

## Part A. One-time setup (about 30 minutes)

### A1. Build the signal chain (battery off, no prop)
Follow the diagram PDF. **Your sensor is the 20 A module** (chip marked ACS712T ELC-20A): sensitivity **100 mV/A**, range +-20 A, output 2.5 V at 0 A.
The PDF was drawn for the 30 A part (66 mV/A); the wiring is identical, only the sensitivity differs. The firmware and website already default to 100 mV/A.
The 3-pin header, left to right with the chip below it, is **GND, OUT, VCC**. The green screw terminal carries the motor current (either direction works).
In short:

| From | To |
|---|---|
| Battery + | switch, 20 A fuse, ACS712 IP+ |
| ACS712 IP- | ESC + |
| Battery - | ESC - |
| ACS712 VCC (right pin) | ESP32 5V (VIN) |
| ACS712 GND (left pin), ESP32 GND, battery - | one common ground |
| ACS712 OUT (middle pin) | 10 k resistor, node A |
| node A | 20 k resistor to GND, and 1 k resistor to node B |
| node B | 15 nF capacitor to GND, and ESP32 **GPIO34** |

Power the ESP32 **only from USB**. Check with a multimeter that battery + and - are not shorted before the first power-on.

### A2. Flash the ESP32
Short version (details in README section 1):
1. Install Arduino IDE 2 and the **esp32 by Espressif** boards package, version **3.3.13** (choose it in the version drop-down; newer 4.x is untested).
   **If your Windows user or folder name has a space** (for example `C:\Users\Arghya Deb Sikder\...`), first copy `firmware\SignalTest` to
   `C:\esp\SignalTest` and open that copy. Otherwise the build can stop with `'C:\Users\Arghya' is not recognized as an internal or external command`.
2. Open `firmware/SignalTest/SignalTest.ino`. Board **ESP32 Dev Module**, partition **Default 4MB with spiffs**, pick the COM port.
3. Click **Upload**. If it says "Failed to connect", hold the **BOOT** button while it says Connecting.

### A3. Give it your Wi-Fi (once)
1. On your phone join the open Wi-Fi **`SignalTest-Setup`** (it appears on first boot).
2. A page opens by itself (else go to `http://192.168.4.1`). Pick your home/lab Wi-Fi (2.4 GHz only), enter the password, **Save and connect**.
3. The ESP32 restarts and joins your Wi-Fi. LED solid = online.

### A4. Read the PIN
Arduino IDE, **Tools > Serial Monitor**, **115200 baud**, press **EN/RST** on the board. You will see
`==== SignalTest PIN: 4821 ====`. This PIN stays the same after restarts. (No laptop? The setup page also shows it.)

### A5. Open the website
Go to the site address on your phone or laptop, type the 4 digits, **Connect**. The header shows the PIN, two status dots
(device, broker) and how old the last data is (green under 2 s). Try it without hardware first by adding `?demo=1` to the address.

---

## Part B. Before every session

1. Fit the **prop guard**, put on **safety glasses**, clamp the board to a heavy table, keep the **20 A fuse** in, prop checked and tight.
2. Throttle (servo tester) at **minimum**. Battery switch **off**.
3. Open the site, enter the PIN. Wait for green "device online" and a fresh data age.
4. **Zero calibration**: Calibrate tab, **Zero current now**, confirm the motor is off. Takes 2 seconds.
   This stores the sensor's 0 A voltage. Check the **DC current** tile on the Live tab reads close to 0.00 A (a few hundredths is fine).
5. Do this again if the room temperature changes a lot or you rewire anything.

---

## Part C. Taking measurements

### C1. First run (no prop, 20 to 30 % throttle)
1. Switch on, raise the throttle slowly, hand on the switch.
2. Live tab: **Peak frequency** should show a steady value, **FFT rpm** = peak x 60 / 42, **SNR** shows green when at least 10 dB.
3. Point the laser tachometer at the reflective tape on the motor bell and type the reading into **Laser tach rpm**.
   You instantly get **Error vs tach** and a PASS/FAIL badge.

### C2. Main test (prop on, six throttle steps)
For throttle **20, 30, 40, 50, 60, 70 %**:
1. Set the throttle with the servo tester and wait about 5 seconds for the rpm to settle.
2. Type the tach rpm on the Live tab (watch the error and SNR for a moment).
3. Go to **Test log**: enter the **throttle %**, **tach rpm** and a **note** (for example "prop on"), press **Record**.
   The ESP32 captures 5 bursts and stores one averaged row (a progress bar shows it).
4. Keep runs short (under 1 minute at high throttle) and feel the ESC and motor for heat between runs.

### C3. Judge the result
- The **scatter plot** (Test log tab) plots FFT rpm against tach rpm. Every point should sit inside the green +-3 % band.
- The table colours each row PASS or FAIL. **The test passes only if all rows pass.**
- **Download CSV** (or Copy CSV) to keep the data. Columns:
  `id, uptime_s, throttle_pct, tach_rpm, fft_rpm, fft_rpm_std, peak_hz, error_pct, snr_db, i_dc_a, i_ripple_rms_a, pass, note`.
  Open it in Excel or Python.

### C4. Robustness tests (project context section 4.4, step 11)
Repeat C2 and put the condition in the note field:
- Add a **1000 uF capacitor across the ESC input** (copies real controller filtering). Note how much SNR drops.
- Lowest usable throttle: lower the throttle until the peak disappears or SNR falls below 10 dB, record that point.
- Response to sudden throttle changes: watch how fast **FFT rpm** follows. The live update rate is in Settings.

---

## Part D. Reading the screen

| Item | Meaning |
|---|---|
| DC current | Average battery current, corrected with your zero calibration and sensor sensitivity |
| Peak frequency | Strongest spectrum line between 500 Hz and 8 kHz (the ripple) |
| FFT rpm | Peak x 60 / (6 x pole pairs) = peak x 60 / 42 |
| SNR | Peak height above the noise floor in dB. Needs at least 10 dB |
| Error vs tach | (FFT rpm - tach rpm) / tach rpm. Needs under 3 % |
| Spectrum chart | Orange dot = detected peak, yellow dashed = where the tach says the peak should be, grey dashed = filter corner, blue band = search band, green line = noise floor |
| Strongest lines | Top peaks and the rpm each would mean. If the strongest line gives 2x or half the tach rpm, a harmonic or the mechanical 1x line is winning |
| Current waveform | AC part of the current over a few milliseconds |
| Header dots | Green = device online / broker connected. Data age: green under 2 s, amber over 2 s, red over 5 s |
| Hold | Freezes the display so you can read a value |

---

## Part E. Settings you may need

- **Calibrate tab**: zero offset, sensor type (ACS712 5/20/30 A presets; use **ACS712-20A, 100 mV/A**, already the default), gain trim from a known current, **R1/R2/R3/C1** values, **pole pairs (7)**.
  If you change the resistor or capacitor values, enter them here: the page shows the divider ratio and the filter corner live.
- **Filter corner**: with 10k/20k/1k/15 nF the corner is about **1.38 kHz**, lower than the 10 kHz in the original notes, because the divider adds
  6.67 k of source resistance. Ripple above it is weakened (about -5 dB at 2.1 kHz, -11 dB at 4.9 kHz). Peak finding still works and
  "filter compensation" corrects the amplitudes. To move the corner to about 10 kHz use R3 = 100 ohm or C1 = 2.2 nF.
- **Settings tab**: sample rate (40 kHz), FFT size (8192), search band (500 to 8000 Hz), averaging, pass limits (3 % and 10 dB), captures per point (5), update rate,
  New PIN, Forget Wi-Fi, Reboot, Defaults.

---

## Part F. When something is wrong

| Problem | Fix |
|---|---|
| "No device with PIN ... found" | Wrong PIN, ESP32 not on Wi-Fi (LED not solid), or its network blocks the broker. Check the Serial Monitor line says `broker OK`; try a phone hotspot |
| "Cannot reach the broker" (website) | Your network blocks WebSocket on port 8884. Switch to mobile data |
| SNR low or no peak | Check the zero calibration, the common ground, that the ACS712 is in the motor power path, and that the motor is under load (prop on). Very low throttle has little ripple |
| Peak at half or double the tach | See "Strongest lines"; check pole pairs = 7 in Calibrate |
| "ADC clipping" warning | The pin reaches 0 V or 3.1 V: re-check the divider (10k/20k) and zero calibration |
| Wi-Fi changed | Hold BOOT for 3 seconds (or Settings > Forget Wi-Fi), then repeat A3 |
| Charts look odd on a phone | Refresh the page; make sure you have the latest version of the site |
| Anything else | README section 8 |

## Part G. Safety (always)
Safety glasses on, prop guard fitted, board clamped, fuse in, throttle at minimum before the switch, hands away from the motor while the battery is connected,
battery unplugged before touching any wiring. Smoke, smell or grinding noise: cut power at once. Full rules: project context section 4.5.

## Part H. Notes
- The 20 A sensor clips above about 20 A. The A2212 with a 1045 prop draws roughly 10 to 12 A at full throttle, so stay within range; avoid stalling the motor.
- At 100 mV/A the sensor gives 66.7 mV per amp at the ESP32 pin (after the 2/3 divider), 50 percent more signal than the 30 A part, which helps the ripple SNR.
- The data goes through a **public** MQTT broker: anyone who knows or guesses your PIN could watch it. Fine for bench tests, not for a product (README section 7).
- This proves the principle on a drone motor only. The next step is the same test on a real easy-bike motor and controller (two or three brands, one sine-wave).
