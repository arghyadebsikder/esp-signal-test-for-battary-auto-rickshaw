# SignalTest Online - code rules

Read PLAN.md (architecture) first; PLAN-v1-local-AP.md sections 4-9 still define the maths and UI content.

## Layout
- `firmware/SignalTest/` Arduino sketch (folder name == `.ino` name). `SignalTest.ino` only wires modules.
- `docs/` the website (GitHub Pages serves this folder). Vanilla JS, no build step, no CDN at runtime.
- `tools/` host tests and dev helpers. Never ship these to the ESP32.

## Rules
- Small, focused files (aim < 300 lines). One job per file. Comment the non-obvious: formulas, units, why.
- Zero third-party firmware libraries. Only Arduino-ESP32 core 3.x libraries and ESP-IDF headers.
- `fft.*`, `dsp.*`, `json_util.*` must stay free of Arduino headers (host-testable).
- Change DSP -> run `tools/dsp_test.cpp`; change JSON helpers -> `tools/json_test.cpp`; both commands are in the file headers.
- Firmware must compile clean: `arduino-cli compile --fqbn esp32:esp32:esp32 firmware/SignalTest`.
- Raw-string literals (`setup_page.h`) use the delimiter `SETUPPAGE`; that word must never appear inside the content.
- Do not name macros after core symbols (`BOOT_PIN`, `LED_BUILTIN` ... clash with the core).
- Topic layout, JSON field names and command ops are a contract between `cloud_link.cpp`, `commands.cpp`,
  `settings_json.cpp`, `docs/link.js`, `docs/demo.js` and the views. Change them together.
- Website: never `alert/confirm/prompt` (use `ST.toast`, `ST.ask`); all paths relative (Pages serves under /<repo>/);
  validate every input; every command shows pending -> ack / timeout.
- `?demo=1` must keep working offline; it is the UI test bench (`tools/browser_test.js`).
- Never commit `secrets.h`. Never disable TLS verification.
