# SignalTest Online

ESP32 bench instrument that measures the **ripple frequency in a battery current** (ACS712 on GPIO34), turns it
into **motor rpm**, and shows everything on a **website hosted on the internet**. The ESP32 joins your Wi-Fi,
shows a **4-digit PIN** on the Serial Monitor, and you type that PIN on the website. No server, no database:
the two talk through a public MQTT broker.

```
 ESP32 --MQTT (tcp 1883)--> broker.hivemq.com --MQTT over WebSocket (wss 8884)--> your phone / laptop browser
```

**Start here: [GUIDE.md](GUIDE.md)** (full start-to-finish guide). Circuit diagram: [hardware/bench-poc-circuit-diagram.pdf](hardware/bench-poc-circuit-diagram.pdf) (drawn for the 30 A sensor; the project uses the **20 A module, 100 mV/A**, header pins GND, OUT, VCC).

Folders: `hardware` (circuit diagram PDF), `firmware/SignalTest` (Arduino sketch), `docs` (the website), `tools` (tests and helpers).
Architecture: `PLAN.md`. Signal chain, DSP and recording maths: `PLAN-v1-local-AP.md` sections 4 to 9.

---

## 1. Flash the ESP32 (Windows, Arduino IDE 2)

1. Install **Arduino IDE 2** from <https://www.arduino.cc/en/software>.
2. Install the USB driver for your board if Windows does not see it as a COM port. Most DevKits use the
   **CP210x** (Silicon Labs) or **CH340** chip; the chip name is printed on the small square chip next to the USB socket.
3. Add the ESP32 boards: **File > Preferences > Additional boards manager URLs**, paste
   `https://espressif.github.io/arduino-esp32/package_esp32_index.json`, OK.
4. **Tools > Board > Boards Manager**, search `esp32`, install **"esp32 by Espressif Systems"**, version **3.3.13**
   (the tested version: pick it in the version drop-down; 2.x will not compile, 4.x is untested). If the compile stops with
   `'C:\Users\<first name>' is not recognized as an internal or external command`, your Windows user or folder name contains a
   space: copy `firmware\SignalTest` to `C:\esp\SignalTest` and compile from there (see Troubleshooting).
5. Open `firmware/SignalTest/SignalTest.ino` (File > Open). All the other files in that folder open as tabs.
6. **Tools** menu settings:
   - Board: **ESP32 Dev Module**
   - Partition Scheme: **Default 4MB with spiffs (1.2MB APP/1.5MB SPIFFS)** (the test log lives in the SPIFFS/LittleFS part)
   - Upload Speed: 921600 (choose 115200 if uploads fail)
   - Port: the new **COM** port that appears when you plug the board in (check Device Manager > Ports if unsure)
7. Click **Upload** (right arrow). If it stops at `Connecting........` with **"Failed to connect to ESP32"**, hold the
   **BOOT** button on the board while it says Connecting, release it when the upload percentage starts.
8. Open **Tools > Serial Monitor**, set **115200 baud**. Press the **EN/RST** button once. You will see:
   ```
   ==== SignalTest PIN: 4821 ====  open https://arghyadebsikder.github.io/esp-signal-test-for-battary-auto-rickshaw/  (Wi-Fi OK, broker OK)
   ```
   The PIN is stored in the ESP32, so it stays the same after a reboot (until you ask for a new one).

The sketch uses **no extra libraries**. Program size is about 88 % of the 1.3 MB app partition, so do not pick a smaller partition scheme.

**arduino-cli alternative** (PowerShell or any shell):
```
arduino-cli config add board_manager.additional_urls https://espressif.github.io/arduino-esp32/package_esp32_index.json
arduino-cli core update-index
arduino-cli core install esp32:esp32
arduino-cli compile --fqbn esp32:esp32:esp32 firmware/SignalTest
arduino-cli upload  --fqbn esp32:esp32:esp32 -p COM5 firmware/SignalTest
arduino-cli monitor -p COM5 -c baudrate=115200
```
(Replace `COM5` with your port; `arduino-cli board list` shows it.)

## 2. First-time Wi-Fi setup

The ESP32 needs your Wi-Fi name and password once (2.4 GHz networks only).

**Option A, hotspot (no code editing):** on first boot, or whenever it cannot join Wi-Fi, the ESP32 opens an **open** hotspot
called **`SignalTest-Setup`**. Join it with your phone. A sign-in page opens by itself (if not, browse to `http://192.168.4.1`).
Tap your network (or type its name), enter the password, **Save and connect**. The ESP32 restarts and joins your Wi-Fi.
The page also shows the PIN. If the password was wrong, the hotspot comes back; just repeat.

**Option B, compile-time:** copy `firmware/SignalTest/secrets_example.h` to `secrets.h` in the same folder, fill in
`WIFI_SSID` and `WIFI_PASS`, upload again. (`secrets.h` is git-ignored.) Wi-Fi saved through the hotspot has priority over this file.

**Forget the Wi-Fi:** hold the **BOOT** button for 3 seconds while the sketch runs, or use Settings > Forget Wi-Fi on the website.

LED on the board: solid = online, fast blink = Wi-Fi OK but no broker, slow blink = no Wi-Fi.

## 3. Open the website and enter the PIN

1. Open <https://arghyadebsikder.github.io/esp-signal-test-for-battary-auto-rickshaw/> (see section 4 for how this URL comes to exist).
2. Type the 4-digit PIN from the Serial Monitor and press **Connect**. `?pin=4821` at the end of the URL connects directly.
3. The header shows the PIN, device and broker status lights and **"updated 0.3 s ago"** (turns amber after 2 s, red after 5 s).

No ESP32 at hand? Open the same URL with **`?demo=1`**: fake data, nothing is sent anywhere.

## 4. Host the website on GitHub Pages

1. Push this repository to GitHub as **`esp-signal-test-for-battary-auto-rickshaw`** under the account `arghyadebsikder`.
2. On GitHub: **Settings > Pages > Build and deployment > Source: Deploy from a branch**, Branch **main**, folder **/docs**, Save.
3. After about a minute the site is live at
   **<https://arghyadebsikder.github.io/esp-signal-test-for-battary-auto-rickshaw/>**.
   (This is also `SITE_URL` in `firmware/SignalTest/config.h`; change it there if you use another name.)

All paths in `docs/` are relative and `mqtt.js` is bundled in `docs/vendor/`, so the site needs nothing from a CDN.
To test locally: `python3 -m http.server -d docs 8000` or `tools/dev_server.sh`, then open `http://localhost:8000/?demo=1`.

## 5. Run a bench session

Safety first: follow section 4.5 of the project context (prop guard, fuse, safety glasses, hands away).

1. **Zero calibration.** Motor power OFF (no current through the ACS712). **Calibrate > Zero current now**. Takes 2 s.
2. Switch on, set a throttle with the servo tester. The **Live** tab shows DC current, peak frequency, FFT rpm and SNR.
3. Read the **laser tachometer** and type the value in **Laser tach rpm**: you see the error in % and **PASS/FAIL**
   (pass = error < 3 % and SNR >= 10 dB; both limits are in Settings).
4. For each throttle step 20, 30, 40, 50, 60, 70 %: **Test log > throttle %, tach rpm, note > Record**.
   The ESP32 captures 5 bursts (Settings > captures per point) and stores one row with mean and standard deviation.
5. After all steps look at the scatter plot (all points should sit inside the green +-3 % band), then
   **Download CSV** (or **Copy CSV**). Undo last and Clear all are available; Clear asks first.
6. Robustness tests (1000 uF capacitor, voltage-only ripple ...): record more rows and put the condition in the note.

The CSV columns are
`id,uptime_s,throttle_pct,tach_rpm,fft_rpm,fft_rpm_std,peak_hz,error_pct,snr_db,i_dc_a,i_ripple_rms_a,pass,note`.
Rows are stored in the ESP32 (they survive reboots); the log holds up to about 450 rows (64 kB).

## 6. Filter corner note (important)

With the project's parts (R1 10k, R2 20k, R3 1k, C1 15 nF) the anti-alias filter corner is **about 1.38 kHz**, not 10 kHz:
the divider's own source impedance (10k || 20k = 6.67k) adds to R3, so `fc = 1 / (2 pi (R1||R2 + R3) C1)`.
Ripple above fc (2.1 kHz at 3000 rpm, 4.9 kHz at 7000 rpm) is attenuated: -5.2 dB at 2.1 kHz and -11 dB at 4.9 kHz.
The peak is still found (SNR is computed on the measured spectrum) and **filter compensation** (Settings, on by default)
corrects the reported amplitudes. If you change the parts, enter the new R1/R2/R3/C1 values in **Calibrate**:
the page shows the divider ratio and the new fc live, and the firmware uses them for current and compensation.

## 7. Security note

The default broker is a **public, open** broker. Anyone who knows or guesses a PIN (or subscribes to the wildcard
`rkbsig/v1/#`) can see that device's data and send it commands (change settings, reboot, forget Wi-Fi). The PIN is a
pairing aid, not a password. That is acceptable for bench tests with a drone motor, not for a product.
Upgrade path: create a private broker (HiveMQ Cloud or EMQX Serverless free tier) with a username and password,
set `MQTT_URI`, `MQTT_USER`, `MQTT_PASS` in `config.h` (the ESP32 side) and enter the WebSocket URL and credentials on the
website (PIN screen > Advanced: broker, or Settings > Broker). The browser stores them in `localStorage`, so only use a
dedicated low-privilege account.

## 8. Troubleshooting

| Symptom | What to check |
|---|---|
| Upload says "Failed to connect" | Hold BOOT while "Connecting...", try another USB cable (data cable, not charge-only), install the CP210x/CH340 driver, lower Upload Speed to 115200 |
| No COM port | Driver missing, or cable is charge-only |
| Compile error about `adc_continuous` or `mqtt_client.h` | esp32 core is 2.x: install 3.3.13 in Boards Manager |
| `'C:\Users\Name' is not recognized as an internal or external command` while compiling | A space in your Windows user name or folder path breaks a build step. Copy `firmware\SignalTest` to `C:\esp\SignalTest` and open it from there. If it still fails, install esp32 core **3.3.13** (not 4.x), and turn on File > Preferences > "Show verbose output during compile" to see the failing command |
| Warning `adc_continuous_config_t::format is deprecated` | Harmless on core 4.x and no longer shown after the `#if` guard in `adc_sampler.cpp` |
| Serial Monitor shows garbage | Set 115200 baud |
| "Wi-Fi: not connected", hotspot appears | Wrong password or 5 GHz-only network; join `SignalTest-Setup` again. Saved Wi-Fi that is only temporarily down is retried automatically after 5 minutes |
| Website: "No device with PIN ... found" | PIN typed wrong, ESP32 offline (LED not solid), broker blocked on the ESP32's network (Serial banner says `broker DOWN`; try a phone hotspot) |
| Website: "Cannot reach the broker" | Your network or firewall blocks WebSocket-TLS on port 8884 (some company/school networks). Try mobile data |
| Data age red | No live message for 5 s: ESP32 lost Wi-Fi or the broker connection |
| Command toast "No reply from the device" | Device offline or busy; look at the header lights |
| Banner "FFT size reduced (RAM)" | 16384 does not fit in memory next to Wi-Fi; use 8192 |
| ADC clipping warning | Pin voltage reaches 0 or ~3.1 V: check divider and zero calibration |
| Two devices show the same data | Should not happen: a new device checks the PIN against the retained status of the topic and picks another if taken (not guaranteed if two boot in the same second). Settings > New PIN |
| Peak at half or double the expected rpm | Look at "Strongest lines": a harmonic or mechanical 1x line is winning |

## 9. Host tests and dev tools

```
g++ -O2 -std=c++17 -Ifirmware/SignalTest tools/dsp_test.cpp firmware/SignalTest/fft.cpp firmware/SignalTest/dsp.cpp -o dsp_test && ./dsp_test
g++ -std=c++17 -Ifirmware/SignalTest tools/json_test.cpp firmware/SignalTest/json_util.cpp -o json_test && ./json_test
tools/dev_server.sh                      # serve docs/ on :8000
NODE_PATH=<playwright> node tools/browser_test.js           # demo-mode UI test + screenshots (needs Chrome)
node tools/local_broker.js / fake_device.js / broker_test.js # real link code against a local or public broker
```

## Hosting

GitHub Pages can be served from branch `main` with either folder `/` (root) or `/docs`. A root `index.html` redirects to `docs/`, and `.nojekyll` files disable Jekyll processing.

Live URL: https://arghyadebsikder.github.io/esp-signal-test-for-battary-auto-rickshaw/
