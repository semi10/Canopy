# Canopy FW: Roadmap

ESP-IDF firmware for the M5Stack NanoC6. System phases are in [System/ROADMAP.md](../System/ROADMAP.md); this file holds the FW tasks.

## Phase 0: Setup
- [x] 0.1 Pick and pin the ESP-IDF version (latest stable release); record it as an FW ADR: **v6.1.1**, FW ADR-001
- [x] 0.2 Install ESP-IDF on Linux (Semion), verify `idf.py --version`: v6.1.1 in `~/esp`; board read back as ESP32-C6FH4 rev v0.2, 4 MB flash
- [x] 0.3 Create the ESP-IDF project skeleton in `FW/` (target `esp32c6`), component layout, `.gitignore`: builds clean; FW ADR-002
- [x] 0.4 Build and flash a smoke test: GPIO19 high, WS2812 on GPIO20 cycles colours (Semion flashes and confirms): red, green, blue, white confirmed 2026-12-19
- [x] 0.5 Minimal NimBLE advertising as "Canopy"; confirm it is visible from a phone BLE app or `canopy-cli`: seen by `canopy-cli scan` at -73 dBm
- [x] 0.6 Enable logging and an interactive debug console over USB serial: `canopy>` REPL confirmed (`version`, `parts`)
- [x] 0.7 Partition table with a 256 KB log partition, NVS and room for OTA: FW ADR-003, confirmed with `parts`

**Done when**: the C6 blinks the RGB LED, advertises over BLE, and logs over USB.

## Phase 1: Hardware bring-up
- [x] 1.1 Moisture: ADC1 channel 1 (GPIO1), 12 dB, with ADC calibration; console command prints averaged readings in mV (ADR-006). Semion measured 1786 mV dry air, 1354 mV in water before wiring; the console reading must match a multimeter within about 30 mV. Done 2026-12-26 (`moisture`, against the bench multimeter on the sensor output): dry air 1773 vs 1783 mV, water 1334-1338 vs 1344-1353 mV, damp soil 1568 vs 1577 mV. The C6 reads a steady 10 mV low, which the two-point calibration cancels; averaged readings hold within ±1 mV, single samples spread by up to about 100 mV, so the trimmed mean (32 samples, 4 dropped each end) is needed
- [x] 1.2 Pump: GPIO2 on/off with a hard timeout; console command `pump <seconds>`. Done 2026-12-26 with the safety layers of ADR-007: on the analyzer `pump 5` held PUMP_EN high for 5.0016 s, `pump stop` cut a 10 s run at 3.52 s, a second start while running and `pump 0` / `pump 61` were refused; PUMP_EN reads 3.307 V while on. The guard task's backstop stop has not been triggered on purpose (it needs a deliberately broken timer)
- [ ] 1.3 Power the Watering Unit's 5 V directly from the 2 A supply (red wire not connected to the C6's Grove 5 V; GND shared). Semion measures the pump's current (steady and start-up) and checks the C6 doesn't reset or show ADC noise while pumping. Also run from the supply alone (no PC on USB) and confirm normal behaviour: IDF drops console output when no USB host is attached, so nothing should stall
- [x] 1.4 Confirm the pump stays off while the C6 boots or resets. The Watering Unit has a 10 kΩ pull-down on PUMP_EN (measured 2026-12-21), so no extra resistor is needed. Done 2026-12-26: no PUMP_EN edge at 0.5 us resolution across a USB reset, `restart` and three esptool resets through the ROM bootloader; undriven PUMP_EN measured 0 V on 2026-12-21
- [x] 1.5 Measure pump flow (Semion: run 30 s into a measuring cup), then set the pump cap and update ADR-007. Measured 2026-12-26: 300 ml in 30 s, so 10 ml/s (600 ml/min), drawing 0.51 A at 5 V; the cap stays at 60 s (at most 600 ml a run), the Host's pump run time picks the amount
- [x] 1.6 Button GPIO9: short press, 2 s hold and triple press from our own pure-logic gesture detector (ADR-004), polled every 10 ms; PC unit tests cover the timing cases: all three gestures confirmed on the board, double press ignored
- [x] 1.7 Blue LED GPIO7: off / steady / 2 Hz blink modes: active high, all three modes confirmed
- [x] 1.8 RGB LED: set colour, green-to-red gradient, 1 Hz red blink: brightness 100/255, green scaled to 50 % so yellow looks clean seen head-on; yellow fixed at 80 % (`led_color.c`)
- [x] 1.9 IR LED GPIO3: RMT carrier (38 kHz) test pattern, verified with Semion's IR receiver (VS1838B, 38 kHz, output low while it sees the carrier) and logic analyzer. Done 2026-12-24: `ir nec 0x10 0x5A` decoded as 0x10 0xEF 0x5A 0xA5, header 9048/4478 us, bit timings within 40 us of NEC, frame 68059 us (68030 sent); the IR LED is on while GPIO3 is high. `ir burst 100` read as 100.0 ms; on `ir burst 1000` the receiver held low for 744 ms, then broke up (its gain control), which a frame of short marks does not reach. The receiver also gives occasional 50-110 us noise pulses for the Phase 6 decoder to ignore
- [x] 1.10 Console diagnostics: `tasks` (per-task stack headroom) and `log_level <tag> <level>`; NimBLE log level down to warnings: all tasks have at least 1.2 KB of stack left; also fixed the console's terminal probe after a reset (late reply broke the first command)
- [x] 1.11 Core dump check: a `crash` console command; confirm `idf.py coredump-info` reads the dump and it fits the 64 KB partition: 4384 bytes (6 %); `coredump` shows task, PC and cause on the device, `coredump-info` decodes it to `cmd_crash`
- [x] 1.12 PC unit tests (ADR-005): CMake project in `FW/test/host/` with Unity from the IDF tree, run with `ctest`; first suite is the gesture detector: `FW/test/host/run`, 16 gesture and 6 LED gradient tests, built with `-Werror` and sanitizers; deliberately broken detector code makes them fail

**Done when**: each peripheral works from a console command; the pump flow is measured.

## Phase 2: Moisture model and settings
- [ ] 2.1 Settings in NVS: automatic watering on/off (default off, System ADR-007), critical % (default 55), pump run time (no default: unset means no automatic watering), soak delay, waterings per day, calibration dry/wet. Decide what boot does when NVS needs an erase (format change): today it erases silently, losing settings and bonds
- [ ] 2.2 Two-point calibration capture (dry/wet) and the raw-to-% conversion
- [ ] 2.3 RGB gradient driven by the current %
- [ ] 2.4 Calibrate with the real pot (Semion)

**Done when**: settings survive a reboot and the RGB LED follows the soil.

## Phase 3: Watering logic
- [ ] 3.1 Brainstorm: state machine states and transitions (hourly sample, water, soak, check, fault, acknowledge, manual, daily limit)
- [ ] 3.2 Decide: what happens when the daily limit is reached while still at or below critical
- [ ] 3.3 Automatic watering runs only with the switch On, the pump run time set and both calibration points set (System ADR-007); each missing condition is reported in Status
- [ ] 3.4 Implement as a pure-logic module with no hardware calls
- [ ] 3.5 Host-side unit tests for every transition
- [ ] 3.6 Wire it to hardware; button gestures (acknowledge, manual water)
- [ ] 3.7 Real dry-pot test (Semion)

**Done when**: unit tests cover every transition and the real test passes.

## Phase 4: Flash log and time
- [ ] 4.1 Record format (time, sequence, raw, type, flags, CRC) and ring buffer over the 256 KB partition
- [ ] 4.2 Power-loss safety: half-written records are detected and skipped
- [ ] 4.3 Time handling: Host time set, uptime + *unsynced* flag before sync
- [ ] 4.4 Event records: watering, fault, acknowledge, settings, calibration, boot, time set
- [ ] 4.5 Unit tests for wrap-around and corruption

**Done when**: records survive power cuts and wrap correctly.

## Phase 5: BLE
- [ ] 5.1 Implement the GATT service per `System/PROTOCOL.md` v1
- [ ] 5.2 Bonding, 1-minute pairing window, 2 connections, blue LED states
- [ ] 5.3 Status notifications, settings, commands, paged log transfer with % conversion
- [ ] 5.4 Fault pushed on raise and on connect

**Done when**: every feature can be driven from `canopy-cli`.

## Phase 6: IR AC control
- [ ] 6.1 Analyse Semion's captured frames; identify the protocol (check known encoders)
- [ ] 6.2 Encoder for power, mode, temperature and fan; each command carries the full state and nothing is stored on the C6 (System ADR-008)
- [ ] 6.3 Test against the real AC at 4 m (Semion)

**Done when**: the AC follows every command.

## Progress

| Phase | Status | Started | Completed |
|-------|--------|---------|-----------|
| 0. Setup | Done | 2026-12-19 | 2026-12-19 |
| 1. Bring-up | In progress | 2026-12-21 | |
| 2. Moisture model | Not started | | |
| 3. Watering logic | Not started | | |
| 4. Log and time | Not started | | |
| 5. BLE | Not started | | |
| 6. IR AC | Not started | | |
