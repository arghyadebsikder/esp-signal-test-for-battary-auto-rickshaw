// config.h - compile-time constants: pins, broker, defaults and limits.
// Everything the user can change at runtime lives in settings.h/.cpp (and the
// Wi-Fi / PIN storage in wifi_setup.cpp / pin_code.cpp); the values here are the
// factory defaults and the allowed ranges.
#pragma once

#define FW_VERSION          "2.0.0"

// ---- Hardware ---------------------------------------------------------------
#define ADC_PIN_GPIO        34      // GPIO34 = ADC1_CH6 (input only, fine for ADC)
#define ADC_CHANNEL_INDEX   6       // ADC1 channel number of that pin
#define SETUP_BTN_GPIO            0       // BOOT button: hold >= 3 s to forget Wi-Fi
#define STATUS_LED_GPIO             2       // on-board LED (blue on most DevKits)
#define BOOT_HOLD_MS        3000

// ---- Network / cloud ---------------------------------------------------------
// Site printed next to the PIN in the Serial banner. Change if you host elsewhere.
#define SITE_URL            "https://arghyadebsikder.github.io/esp-signal-test-for-battary-auto-rickshaw/"
// Broker used by the ESP32 (plain TCP). The website uses the WebSocket-TLS port of
// the SAME broker (HiveMQ: 8884 /mqtt); change both when you move to a private broker.
#define MQTT_URI            "mqtt://broker.hivemq.com:1883"
#define MQTT_USER           ""      // leave empty for the public broker
#define MQTT_PASS           ""
#define TOPIC_ROOT          "rkbsig/v1"   // full topic: TOPIC_ROOT "/" PIN "/" name
#define SETUP_AP_SSID       "SignalTest-Setup"   // open hotspot for first-time Wi-Fi setup
#define STA_TIMEOUT_MS      20000
#define SETUP_AP_RETRY_MS   300000        // if Wi-Fi was saved but unreachable, retry after 5 min idle
#define PIN_MIN             1000
#define PIN_MAX             9999
#define COLLISION_WINDOW_MS 2500          // wait for a retained foreign status after subscribing
#define STATUS_PERIOD_MS    30000
#define BANNER_PERIOD_MS    15000

// ---- Signal chain defaults (see PLAN-v1-local-AP.md section 4) ---------------
#define DEF_SENS_MV_PER_A   100.0f   // ACS712-20A module (marked ACS712T ELC-20A): 100 mV/A, +-20 A
#define DEF_R1_K            10.0f    // divider top, kOhm
#define DEF_R2_K            20.0f    // divider bottom, kOhm
#define DEF_R3_K            1.0f     // RC filter series resistor, kOhm
#define DEF_C1_NF           15.0f    // RC filter capacitor, nF
#define DEF_ZERO_MV         1650.0f  // pin mV at 0 A (replaced by Zero calibration)
#define DEF_GAIN            1.0f
#define DEF_POLE_PAIRS      7
#define DEF_COMM_K          6        // commutations per electrical cycle (six-step)
#define DEF_FS              40000
#define DEF_FFT_N           8192
#define DEF_FMIN            500
#define DEF_FMAX            8000
#define DEF_AVG             1
#define DEF_COMP            1
#define DEF_ERR_LIMIT       3.0f     // percent
#define DEF_SNR_LIMIT       10.0f    // dB
#define DEF_CAPTURES        5
#define DEF_PUB_HZ          3        // live messages per second

// ---- Limits ------------------------------------------------------------------
#define ADC_DISCARD_SAMPLES 256      // dropped at the start of each burst
#define SPEC_POINTS         256      // points in the published spectrum
#define WAVE_POINTS         200      // samples in the published waveform
#define HEAP_RESERVE        70000    // bytes kept free for Wi-Fi/lwIP/MQTT runtime when sizing FFT buffers
#define MIN_FFT_N           1024     // smallest FFT size the automatic fallback will pick
#define LOG_PATH            "/log.csv"
#define LOG_MAX_BYTES       64000    // refuse new rows beyond this size (~450 rows)
#define LOG_CHUNK_ROWS      25       // rows per MQTT 'log' message
#define MSG_BUF_BYTES       8192     // one outgoing JSON message
