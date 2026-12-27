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
- [x] 1.3 Final power wiring (System ADR-009): the 5 V 3 A barrel supply feeds a Grove Y-splitter through a soldered Grove lead; the splitter powers the C6 (Grove 5 V) and the Watering Unit. Check: the supply reads 5 V at the splitter with the pump on, the C6 doesn't reset while pumping, and the moisture shift while pumping is measured (expected to stay; Phase 3 never samples during a run). Measured in the development setup (the C6's red Grove wire disconnected, the C6 on USB). Then reconnect the red wire, unplug USB, run from the barrel supply alone and confirm normal behaviour: IDF drops console output when no USB host is attached, so nothing should stall. Done 2026-12-26 with the bench supply (5.0 V) standing in for the barrel supply, feeding the splitter through the soldered Grove lead: in water the pump drew 0.521 A (0.527 A peak, about 1 s ramp) with the supply holding 4.99 V, and the C6 did not reset; moisture read +14 to +19 mV high while pumping (1776 → 1790-1794 mV in dry air) and recovered as soon as the pump stopped, the same shift as before the splitter, because the pump current still returns through the Watering Unit's GND wire. From the supply alone (red wire connected, no USB) the C6 drew a steady 50-51 mA for 20 s with no dips and advertised as "Canopy" at -58 to -65 dBm
- [x] 1.4 Confirm the pump stays off while the C6 boots or resets. The Watering Unit has a 10 kΩ pull-down on PUMP_EN (measured 2026-12-21), so no extra resistor is needed. Done 2026-12-26: no PUMP_EN edge at 0.5 us resolution across a USB reset, `restart` and three esptool resets through the ROM bootloader; undriven PUMP_EN measured 0 V on 2026-12-21
- [x] 1.5 Measure pump flow (Semion: run 30 s into a measuring cup), then set the pump cap and update ADR-007. Measured 2026-12-26: 300 ml in 30 s, so 10 ml/s (600 ml/min), drawing 0.51 A at 5 V; the cap stays at 60 s (at most 600 ml a run), the amount is set in ml and converted with a flow rate setting (System ADR-007, amended)
- [x] 1.6 Button GPIO9: short press, 2 s hold and triple press from our own pure-logic gesture detector (ADR-004), polled every 10 ms; PC unit tests cover the timing cases: all three gestures confirmed on the board, double press ignored
- [x] 1.7 Blue LED GPIO7: off / steady / 2 Hz blink modes: active high, all three modes confirmed
- [x] 1.8 RGB LED: set colour, green-to-red gradient, 1 Hz red blink: brightness 100/255, green scaled to 50 % so yellow looks clean seen head-on; yellow fixed at 80 % (`led_color.c`)
- [x] 1.9 IR LED GPIO3: RMT carrier (38 kHz) test pattern, verified with Semion's IR receiver (VS1838B, 38 kHz, output low while it sees the carrier) and logic analyzer. Done 2026-12-24: `ir nec 0x10 0x5A` decoded as 0x10 0xEF 0x5A 0xA5, header 9048/4478 us, bit timings within 40 us of NEC, frame 68059 us (68030 sent); the IR LED is on while GPIO3 is high. `ir burst 100` read as 100.0 ms; on `ir burst 1000` the receiver held low for 744 ms, then broke up (its gain control), which a frame of short marks does not reach. The receiver also gives occasional 50-110 us noise pulses for the Phase 6 decoder to ignore
- [x] 1.10 Console diagnostics: `tasks` (per-task stack headroom) and `log_level <tag> <level>`; NimBLE log level down to warnings: all tasks have at least 1.2 KB of stack left; also fixed the console's terminal probe after a reset (late reply broke the first command)
- [x] 1.11 Core dump check: a `crash` console command; confirm `idf.py coredump-info` reads the dump and it fits the 64 KB partition: 4384 bytes (6 %); `coredump` shows task, PC and cause on the device, `coredump-info` decodes it to `cmd_crash`
- [x] 1.12 PC unit tests (ADR-005): CMake project in `FW/test/host/` with Unity from the IDF tree, run with `ctest`; first suite is the gesture detector: `FW/test/host/run`, 16 gesture and 6 LED gradient tests, built with `-Werror` and sanitizers; deliberately broken detector code makes them fail

**Done when**: each peripheral works from a console command; the pump flow is measured.

## Phase 2: Moisture model and settings
- [x] 2.1 Settings in NVS, one key per setting (FW ADR-008), with the ranges, defaults and refusals of System ADR-010; console `settings`, `set <key> <value>`. When NVS must be erased at boot: erase, carry on, raise the *settings reset* flag (System ADR-010). Done 2026-12-26 on the board: refusals give their reasons (crit 99 %, 600 ml, 400 ml at 5.0 ml/s needs 80.0 s, a flow rate too low for the stored amount, wet not 100 mV below dry); accepted values survive `restart`; an NVS image with no free page is erased at boot, the defaults load and the flag is raised, stays raised across a reboot, and `settings ack` clears it for good
- [x] 2.2 Two-point calibration capture (dry/wet: 10 samples 1 s apart, spread ≤ 20 mV, not while pumping, dry ≥ wet + 100 mV; console `calibrate dry|wet`) and the raw-to-% conversion (clamped 0-100, System ADR-010); the ml-to-run-time conversion (amount ÷ flow rate; refuse above 500 ml or 75 s), with PC unit tests. The pump takes milliseconds (`pump_run_ms()`, cap 75 000 ms kept in the pump module, System ADR-007) so amounts are not rounded to 10 ml steps; the cap constant moves to a header with no ESP-IDF includes so the pure conversion and its tests can use it (Phase 1 review). Done 2026-12-26: 6 PC test suites pass; on the board dry 1776 mV (spread 4 mV) in air and wet 1333 mV (spread 3 mV) in water, then `moisture` reads 100 % in water and 0 % in air; `calibrate` is refused while the pump runs and when the point breaks the 100 mV order; `pump 5` holds PUMP_EN for 5.0015 s on the analyzer, `pump 75` is accepted and `pump 76` refused
- [x] 2.3 Sample every minute (skipped while the pump runs) and drive the RGB gradient from the %; steady dim white when there is no valid % (not calibrated, or outside 100-3100 mV) (System ADR-010). Done 2026-12-26 (`main/sampler.c`, dim white = 16/255 per channel, Semion's check): readings 60 s apart; with the sensor dipped in water between two readings the LED went from red (0 %, 1776 mV) to green (100 %, 1332 mV) at the next one, about 40 s later; dim white when not calibrated and when the unpowered sensor reads 8 mV (out of range); a reading due during a pump run waited until 2.1 s after `pump stop`; a successful `set` or `calibrate` triggers a reading at once; `led` debug commands keep the LED through a reading until `led auto`; the sampler task has 2336 B of stack left
- [x] 2.4 Calibrate with the real pot (Semion): the wet point. Done 2026-12-26: on the air/water scale (1776 / 1333 mV) the pot read 1705 mV a few hours after a thorough watering, and 1645 mV (30 %) once the sensor was pushed in to its line and the soil pressed around it, steady within ±3 mV over 30 readings. So the points are taken in the soil (System ADR-010, amended, Semion's call): wet = 1645 mV (the mean of those 30 readings, spread 5 mV), dry unset until the pot has dried out (task 3.7)
- [x] 2.5 FW CI: a GitHub Actions Linux job that runs the PC tests (`FW/test/host`) and builds the firmware in the `espressif/idf:v6.1.1` image on every PR (Phase 1 review). Done 2026-12-26 (`.github/workflows/fw.yml`): the first run on PR #3 passed in 2 min 25 s, 4 test suites with gcc 13.3 and sanitizers, app 0xb1990 bytes as on the PC
- [x] 2.6 Phase 2 architecture review. Done 2026-12-26: the *settings reset* flag is also raised when a marker key is missing at boot, since NVS drops corrupt pages by itself without an error (System ADR-010, amended, Semion's call); checked on the board: the first boot without a marker raised the flag with the stored values kept, and after `settings ack` it stayed clear across `restart`; the sampler and `moisture` read both calibration points in one call; follow-ups in 3.1 (sampler into the app task, calibration as a job) and 5.3 (several settings at once, every no-valid-% reason in Status); FW ADR-008 corrected on power cuts between key writes

**Done when**: settings survive a reboot and the RGB LED follows the soil.

## Phase 3: Watering logic
- [x] 3.1 Brainstorm: state machine states and transitions (hourly sample, water, soak, check, fault, acknowledge, manual, daily limit). From the Phase 1 review: one app task with an event queue receives every input (button, BLE, timers, console) and is the only caller of the pump, LEDs and log (record as an FW ADR); the pump reports the end of a run with its reason (time up, stopped, guard) through an on-stop callback; a sample due while the pump runs waits until it stops plus 2 s (the reading shifts up to +19 mV while pumping, task 1.3). From the Phase 2 review: the minute sampler (`main/sampler.c`, task 2.3) becomes a timer event of the app task, which then owns the RGB LED; the 2 s wait uses the pump's on-stop callback in place of polling; the hourly sample joins it. A calibration point (10 readings over about 10 s) runs as a job in the app task, never blocking its caller (the BLE task in Phase 5), and its result is reported through Status. Done 2026-12-27: the behaviour is System ADR-011 (a rolling 24 h limit on automatic runs only, the fault, warning, check due and runs kept across a reboot, the hourly reading from boot, and nine edge-case rules, each Semion's call); the structure is FW ADR-009 (the app task, `components/watering/` with the pure logic and its NVS store, calibration as a job, the pump's on-stop callback, a press while pumping stops the pump)
- [x] 3.2 Decide: what happens when the daily limit is reached while still at or below critical. Decided 2026-12-27 (System ADR-011, Semion's call): a daily-limit warning that doesn't block (Status flag and Host toast, no red blink); the C6 waters again at the first hourly reading the limit allows; the warning clears at the next automatic watering whose check passes, or on a fault acknowledgement
- [x] 3.3 3.3 Automatic watering runs only with the switch On, the watering amount set and both calibration points set (System ADR-007); each missing condition is reported in Status. Done 2026-12-27 on the board: console `status` lists every reason automatic watering would not start (switched off, no amount, not calibrated, out of range, fault, daily limit, a run or check under way) with the command that fixes it, from `watering_blockers()`; the BLE Status carries the same bits in Phase 5
- [x] 3.4 Implement as a pure-logic module with no hardware calls (`components/watering/watering.c`, FW ADR-009): every rule of System ADR-011, and the state the store keeps. Done 2026-12-27: one call per event (hourly or check reading, pump ended with its reason, manual start, stop, acknowledge, clock set) with the uptime, the clock time and the settings; it returns the actions (save first, then the pump, the check timer, the log records) and refusals with their reason; `watering_blockers()` gives every reason automatic watering would not start (for 3.3). Builds clean in the firmware; not wired up yet. Two points settled in code: no new automatic run while one is still due its check, and a run ended by the pump's guard counts as ended on time (the check follows)
- [x] 3.5 Host-side unit tests for every transition, including reboots (state reloaded, clock set or not), the rolling 24 h limit and the nine edge-case rules. Done 2026-12-27: `test_watering`, 48 tests, 7 PC suites pass; four deliberate breaks (critical compared with >=, the acknowledgement not clearing the warning, an early stop keeping the check due, the run count one low) each fail the suite
- [x] 3.6 Wire it to hardware (FW ADR-009): the app task replaces `main/sampler.c`; the pump's on-stop callback; `GESTURE_PRESS` and the stop on a press while pumping; the watering state store in NVS namespace `watering`; calibration as a job; console `water`, `water stop`, `ack`, `status`; button gestures (acknowledge, manual water). A console `water` command goes through the app task like the button and BLE; `pump` stays a raw debug command that bypasses the logic (no log record, no daily count) and the README says so. A debug command cancels the stop timer mid-run, and the analyzer confirms the guard stops the pump about 1 s late (Phase 1 review). Done 2026-12-27 on the board (development setup, the bench supply standing in for the barrel supply; a temporary dry point in air, 30 ml, 1 min soak):
  - Manual: `water` refused with no amount; a 30 ml run lasted 3.0 s; a start while running refused; `water stop` stopped it after 1004 ms. Button: a 2 s hold started a run, a press 0.5 s into it stopped the pump on the press and was taken as nothing else, a short press with no fault did nothing.
  - Automatic (`water hourly`): a dry reading started a 3 s run, counted before the pump started; the check 60.3 s after the stop, still in air, raised the fault; the RGB LED blinked red at 1 Hz and turned steady red after a short press acknowledged it. At the limit (1 a day) a dry reading raised the daily-limit warning without blocking; with 2 a day the next run's check, the sensor moved into water during the soak (100 %, 1333 mV), passed and cleared the warning.
  - Kept across a reset: the fault, the warning and the counted runs; a `restart` 1 s into an automatic run came back with the pump off and the check due, taken 60.3 s after boot (it raised the fault, the sensor in air).
  - Guard: `pump guard 3` held PUMP_EN high 4.390 s on the analyzer (1.39 s late, one clean pulse); the calibration job set the dry point (10 readings, 2 mV spread) without blocking; the app task has 2640 B of its 4096 B stack left.
  - Fixed on the way: `status` showed 0 for the next minute and hourly reading (`esp_timer_get_expiry_time()` refuses periodic timers; now counted from the timers' start) and a stale pump elapsed time (now read live).
- [ ] 3.7 Real dry-pot test (Semion). First the dry calibration point in the same pot once its soil is truly dry (System ADR-010; refused if it does not read at least 100 mV above the 1645 mV wet point). Then set the critical level from the readings logged as it dried

**Done when**: unit tests cover every transition and the real test passes.

## Phase 4: Flash log and time
- [ ] 4.1 Record format (time, sequence, raw, type, flags, CRC) and ring buffer over the 256 KB partition
- [ ] 4.2 Power-loss safety: half-written records are detected and skipped
- [ ] 4.3 Time handling: Host time set, uptime + *unsynced* flag before sync
- [ ] 4.4 Event records: watering, automatic run stopped early (and by whom), daily-limit warning raised and cleared, fault, acknowledge, settings, calibration, boot, time set (System ADR-011)
- [ ] 4.5 Unit tests for wrap-around and corruption

**Done when**: records survive power cuts and wrap correctly.

## Phase 5: BLE
- [ ] 5.1 Implement the GATT service per `System/PROTOCOL.md` v1
- [ ] 5.2 Bonding, 1-minute pairing window, 2 connections, blue LED states
- [ ] 5.3 Status notifications, settings, commands, paged log transfer with % conversion. From the Phase 2 review: a change of several settings is checked as a whole, then its keys are written in an order where every step passes the rules (FW ADR-008); Status carries every reason there is no valid % as its own flag (not calibrated, out of range), since one can hide the other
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
| 1. Bring-up | Done | 2026-12-21 | 2026-12-26 |
| 2. Moisture model | Done | 2026-12-26 | 2026-12-26 |
| 3. Watering logic | In progress | 2026-12-27 | |
| 4. Log and time | Not started | | |
| 5. BLE | Not started | | |
| 6. IR AC | Not started | | |
