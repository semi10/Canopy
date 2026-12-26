# Canopy FW: Architecture Decisions

FW-specific ADRs. System-wide decisions (framework, protocol, log design, safety rules) are in [System/DECISIONS.md](../System/DECISIONS.md). Use the template there.

---

## ADR-001: ESP-IDF version pinned to v6.1.1

**Date**: 2026-12-19
**Status**: Accepted

**Context**: System ADR-001 chose ESP-IDF. The firmware must build the same way on every machine and stay supported for the life of the device. On 2026-12-19 the release lines were: v6.1.1 (latest stable, 2026-11-16), v6.0.3, v5.5.7 (older maintained line), and v6.2-beta1 (pre-release).

**Decision**: Build with ESP-IDF **v6.1.1**, exact tag. The project manifest (`FW/main/idf_component.yml`) restricts the IDF version to `>=6.1.1,<6.2`, so building with any other line fails. Moving to a later v6.1.x bugfix release, or to v6.2+, is a deliberate change that updates this ADR and `FW/README.md`.

**Reasoning**:
- It is the newest stable release, and Espressif supports each minor line for 30 months from its first release (v6.1: 2026-08-27), so updates continue until about early 2029.
- Everything Canopy needs is in it on the C6: NimBLE, the RMT TX driver (IR and WS2812), oneshot ADC with calibration, NVS, custom partition tables, and the USB Serial/JTAG console.
- Starting on v6 avoids a v5 to v6 migration later (v6 removed the legacy drivers).

**Alternatives considered**:
- **v5.5.x**: rejected. It is older, closer to end of support, and would need migrating to v6 later.
- **v6.0.x**: rejected. Same major version, but a shorter support window than v6.1 and no benefit.
- **v6.2-beta1**: rejected. Not a stable release.
- **Floating "latest" or the `release/v6.1` branch**: rejected. Builds would not be reproducible.

**Consequences**: Managed components (for example `espressif/led_strip`) must support IDF 6.1. Some examples and forum answers online still target v5 APIs and need adapting.

---

## ADR-002: Build configuration: `sdkconfig.defaults` is the source, `dependencies.lock` is committed

**Date**: 2026-12-19
**Status**: Accepted

**Context**: ESP-IDF generates `sdkconfig` (about 2,000 lines) from `sdkconfig.defaults`, and the component manager writes `dependencies.lock` with the exact versions of downloaded components.

**Decision**: Only `FW/sdkconfig.defaults` is committed; `FW/sdkconfig` is generated and ignored. A setting changed in `menuconfig` must be copied into `sdkconfig.defaults` to count. `FW/dependencies.lock` **is** committed, so every build uses the same component versions (for example `espressif/led_strip` 3.1.1).

**Reasoning**: The defaults file shows only what Canopy deliberately changes, so diffs stay readable. The lock file makes builds reproducible, which is the same goal as pinning IDF in ADR-001.

**Alternatives considered**:
- **Commit `sdkconfig`**: rejected. Huge diffs that hide the few real choices, and it churns on every IDF update.
- **Ignore `dependencies.lock`** (the original `.gitignore`): rejected. Component versions could drift between machines.

---

## ADR-003: Flash partition layout with two app slots

**Date**: 2026-12-19
**Status**: Accepted

**Context**: 4 MB flash. The log needs its own 256 KB partition (System ADR-006). Changing the partition table later requires erasing the whole flash, which loses the log and the BLE bonds.

**Decision** (`FW/partitions.csv`):

| Partition | Type | Offset | Size |
|-----------|------|--------|------|
| `nvs` | data/nvs | 0x9000 | 80 KB |
| `otadata` | data/ota | 0x1D000 | 8 KB |
| `phy_init` | data/phy | 0x1F000 | 4 KB |
| `ota_0` | app | 0x20000 | 1.75 MB |
| `ota_1` | app | 0x1E0000 | 1.75 MB |
| `log` | data/0x40 | 0x3A0000 | 256 KB |
| `coredump` | data/coredump | 0x3E0000 | 64 KB |
| spare | | 0x3F0000 | 64 KB |

**Reasoning**:
- **Two app slots, though OTA updates are not planned**: firmware is updated over USB. The slots cost nothing (the app is about 0.25 MB now and expected under 1 MB), and they let OTA (for example over BLE from the Host) be added later without re-partitioning.
- **NVS 80 KB**: settings, calibration and bonds need far less. The space before the 64 KB-aligned first app slot would otherwise be lost, and a bigger NVS wears more slowly.
- **Core dump**: a crash in the office can be read back later over USB (`idf.py coredump-info`).
- **Log subtype 0x40**: the first custom data subtype; the firmware finds it by its label `log`.

**Alternatives considered**:
- **Single factory app slot**: rejected by Semion. It frees space nothing needs and makes OTA a re-partitioning job.
- **Default 24 KB NVS**: rejected. Same flash use, less wear headroom.

**Consequences**: The app must stay under 1.75 MB. `idf.py build` checks this.

---

## ADR-004: Button gestures: our own detector, not `espressif/button`

**Date**: 2026-12-21
**Status**: Accepted

**Context**: The button (GPIO9, also the boot strap pin) needs three gestures (System OVERVIEW): short press, 2 s hold and triple press. A short press may only be reported once the triple-press window has passed without further presses.

**Decision**: A small pure-logic gesture detector of our own. The button module reads GPIO9 every 10 ms and feeds the level and the time into the detector, which returns at most one gesture per call. Polling every 10 ms also debounces the contacts. "Press again to stop" after a 2 s hold is not a separate gesture: it is a short press that the watering logic interprets while the pump runs.

**Rules** (agreed with Semion, 2026-12-22):

| Rule | Behaviour |
|---|---|
| Debounce | A new pin level counts after it has held for 30 ms (3 reads 10 ms apart) |
| Short press | Released before 2 s; reported once 400 ms pass with no new press |
| Triple press | Three presses, each starting within 400 ms of the previous release; reported at once on the third press |
| 2 s hold | Reported while still held, at 2 s; nothing more on release |
| Double press | No action |
| 4 or more presses | One triple press; further presses are ignored until a 400 ms pause |
| Short press, then hold | A hold; the earlier short press is dropped |
| Pin | GPIO9 input with the internal pull-up; pressed reads low |

A short press (fault acknowledge) therefore acts about 0.4 s after release. Times are compared as unsigned differences, so the 32-bit millisecond clock may wrap (every 49.7 days) without effect.

**Reasoning**: About 100 lines, unit-tested on the PC (ADR-005) including the timing edge cases a finger can't hit reliably. It behaves exactly as OVERVIEW.md says, with no extra dependency.

**Alternatives considered**:
- **`espressif/button` component**: rejected. Less of our code, but another dependency whose timing is tuned through settings rather than tested by us, and the "short press only after the triple window" rule would still need logic on top of its events.

---

## ADR-005: Code layering and PC unit tests

**Date**: 2026-12-21
**Status**: Accepted

**Context**: The watering logic must be unit-tested on the PC (System roadmap, Phase 3), and the button detector (ADR-004) needs tests now.

**Decision**:
- **Three layers.** Hardware components (`components/<name>/`) own a peripheral and have no console code. Pure-logic modules contain no ESP-IDF or FreeRTOS headers; time and inputs are passed in as arguments. Console commands live in `main/cmd_<name>.c`, one file per area.
- **PC tests** live in `FW/test/host/`: a plain CMake project built with the PC's gcc. It compiles only the pure-logic sources plus Unity, taken from the installed ESP-IDF tree (`$IDF_PATH/components/unity/unity`), so nothing extra is downloaded. Run with `ctest`. Set up in Phase 1, starting with the button detector.

**Reasoning**: Keeping the logic free of ESP-IDF headers is what makes it testable on the PC at all. Unity is the framework ESP-IDF itself uses, and taking it from the pinned IDF tree keeps its version pinned too (ADR-001). A plain CMake project is simpler than ESP-IDF's `linux` target, which v6.1.1 still lists as a preview target.

**Alternatives considered**:
- **ESP-IDF `linux` target**: rejected for now. Preview target in v6.1.1, and it builds the whole IDF component graph for a few pure files.
- **Tests on the device only**: rejected. Timing cases are hard to hit on hardware, and the tests could not run in CI.

**Consequences**: The PC tests can later run on a GitHub Actions Linux runner in seconds.

---

## ADR-006: Moisture readings are calibrated millivolts

**Date**: 2026-12-21
**Status**: Accepted

**Context**: System ADR-006 stores the "raw" moisture reading in the log and converts it to % on the C6. "Raw" could mean ADC counts or the voltage after ESP-IDF's ADC calibration.

**Decision**: The moisture module reports the sensor voltage in millivolts, using ESP-IDF's ADC calibration (factory correction data in the chip's eFuses). This value is what the log stores (uint16), what the dry/wet calibration points hold, and what the console prints. ADC1 channel 1 at 12 dB attenuation, the widest input range.

**Reasoning**: Millivolts can be checked with a multimeter. If the C6 is ever replaced, the old log and the old dry/wet points still mean the same thing; raw counts differ a little from chip to chip. The record size is the same.

**Alternatives considered**:
- **ADC counts (0 to 4095)**: rejected. Tied to one chip and harder to compare with a measurement.

**Consequences**: Measured on the U101 (2026-12-21): 1786 mV in dry air, 1354 mV in water, so higher means drier and the two-point conversion must not assume dry < wet. The span of about 430 mV is several hundred ADC steps, plenty for whole percent. 12 dB leaves the most headroom above the 1.79 V dry end; the exact range per attenuation is in the ESP32-C6 datasheet (ADC Characteristics), and task 1.1 checks the readings against a multimeter.

---

## ADR-007: Pump safety layers

**Date**: 2026-12-26
**Status**: Accepted

**Context**: A pump that keeps running floods the office. It must stop even if the code that started it, a timer or the whole firmware fails. The pump runs from the Watering Unit's PUMP_EN (GPIO2, active high).

**Decision**: Five independent layers, each enough on its own to stop the pump:
1. **Hardware:** the Watering Unit's 10 kΩ pull-down holds PUMP_EN low whenever GPIO2 is not driven: during reset, in the ROM bootloader, while flashing and before `app_main`. Task 1.4 confirms this.
2. **Off first:** `pump_init()` is the first call in `app_main` and drives GPIO2 low (level set before the pin becomes an output). `esp_restart()` drives it low again through a shutdown handler.
3. **Hard cap in the module:** `pump_run_ms()` refuses anything outside 1 to `PUMP_MAX_MS` (75 000 ms since 2026-12-26, System ADR-007; it was 60 s) and has no "on" without a time. Callers (console, watering logic, BLE) cannot get around it.
4. **Two stops:** a one-shot `esp_timer` stops the pump on time; a separate guard task checks every 0.5 s and stops it if it is still on 1 s after the planned stop.
5. **Watchdog reset:** the guard task is watched by the task watchdog, and the watchdog now panics (`CONFIG_ESP_TASK_WDT_PANIC=y`). A hung guard or a starved idle task resets the chip within 5 s, and the reset drops back to layer 1.

**Reasoning**: Each layer covers a different failure: a caller bug (3), a lost timer (4), a hung or starved firmware (5), a crash or reset (1). The guard costs one small task and needs no hardware timer.

**Alternatives considered**:
- **Timer only**: rejected. A stuck `esp_timer` task would leave the pump on.
- **A dedicated hardware timer driving the pin**: not needed. The watchdog reset plus the pull-down gives the same end result with less code.

**Consequences**: A watchdog timeout is now a reboot rather than a log line, so long blocking work must not starve the idle task. Task 1.5 measured 10 ml/s. Since 2026-12-26 the settings limit a run to 500 ml (50 s at 10 ml/s) and the module's cap is 75 s, which covers 500 ml down to 6.7 ml/s; the module cannot measure ml, so the cap stays in time.

---

## ADR-008: Settings in NVS: one key per setting

**Date**: 2026-12-26
**Status**: Accepted

**Context**: Task 2.1 stores the settings and calibration points of System ADR-010 in NVS. They must survive firmware updates that add or drop settings.

**Decision**: Each setting has its own NVS key in one namespace (for example `auto_on`, `crit_pct`, `amount_ml`, `flow_dml`, `soak_min`, `per_day`, `cal_dry_mv`, `cal_wet_mv`). At boot every key is loaded and checked against its range; a missing or invalid one falls back to its default and is logged. A change from the Host that sets several values is checked as a whole first, then written key by key.

**Reasoning**: A new setting is a new key that loads its default, and a dropped one is ignored: no format version and no migration code, and the calibration points are never put at risk by a layout change. One bad value falls back alone. Each NVS entry already has its own CRC and is written atomically, which is what a versioned blob would add. NimBLE keeps the bonds in NVS the same way.

**Alternatives considered**:
- **One struct as a blob with a version and CRC**: rejected. Every layout change needs migration code or loses everything, calibration included, and one CRC failure loses all settings. Its one advantage, all values changing together, is not needed: the settings are independent apart from amount and flow rate, which are checked before writing, and the pump module's 75 s cap holds regardless.

**Consequences**: A power cut between two key writes can leave some old values, each still valid on its own, but the pair may break a rule between them (amount ÷ flow rate above 75 s, or the calibration order). The boot check then unsets the amount, or both calibration points, and logs it (Phase 2 review). Writing the keys of a change in an order where every step passes the rules avoids this (task 5.3).
