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

**Consequences**: A power cut between two key writes can leave some old values, each still valid on its own, but the pair may break a rule between them (amount ÷ flow rate above 75 s, or the calibration order). The boot check then unsets the amount, or both calibration points, and logs it (Phase 2 review). A change from the Host writes its keys in an order where every step passes the rules, which avoids this (ADR-012).

---

## ADR-009: App task, pure watering logic and the watering state store

**Date**: 2026-12-27
**Status**: Accepted (Phase 3 brainstorm)

**Context**: Phase 3 adds the watering cycle of System ADR-011. Its inputs come from several tasks: the button task, the pump's timer and guard, timers, the console and, from Phase 5, BLE. Today the minute sampler has its own task that polls `pump_running()` and draws the RGB LED, and `settings_calibrate()` blocks its caller for about 10 s, which the BLE task must never do. The cycle has to be unit-tested on the PC (ADR-005) and its state kept across a reboot (System ADR-011).

**Decision**:
- **One app task with an event queue (`main/app.c`).** Every input becomes an event for it: button gestures and presses, the pump stopping, timers (the minute reading, the hourly reading, the check, a calibration step), console commands and, later, BLE commands. Timers, the button and the pump post task notification bits, which never block the sender (the pump's stop timer runs in the same esp_timer task) and cannot be lost to a full queue; commands go on a queue (task 3.6). The app task is the only caller of the pump, the RGB LED and the watering state store. It writes the log's watering, boot and time records; the settings module writes its own records (ADR-010, amended in the Phase 4 brainstorm). Commands get their result back (accepted, or refused with the reason) through a reply the caller waits on; the app task itself never waits on a caller.
- **The minute sampler joins the app task.** `main/sampler.c` and its task go: the minute and hourly readings are timer events (periodic `esp_timer`s from boot), the LED is drawn by the app task, and a reading due while the pump runs is taken 2 s after the pump's stop event, with no polling. The `led` debug override stays.
- **The pump reports each stop.** `pump_set_on_stop()` registers a callback that receives the reason: time up, stopped (`pump_stop()`), or guard (the backstop of ADR-007). It runs in the timer, guard or calling task, so it only posts an event. The pump's own limits are unchanged.
- **A press while the pump runs.** The button detector also reports the debounced press itself (a new `GESTURE_PRESS`, at once, before any short press, hold or triple). The button callback asks the pump module whether it is running (a read, no control); if it is, it posts a "stop" event and the detector drops the rest of that press and ignores further presses until a 400 ms pause, as after a triple press (System ADR-011, rule 2). The app task then stops the pump.
- **Pure watering logic (`components/watering/watering.c`)**, no ESP-IDF or FreeRTOS headers (ADR-005). It holds the cycle (idle, automatic run, soak, check due), the fault, the daily-limit warning and the automatic runs of the last 24 hours. One call takes an event (an hourly or check reading with its % or no valid %, the pump stopped with its reason, a manual start or stop with who asked, an acknowledgement, the clock set), the uptime, the clock time if set, and the settings, and returns the actions for the app task: start the pump for N ms, stop it, set or cancel the check timer, save the state, log an event, and the reason for a refusal. Every rule of System ADR-011 lives here and is tested on the PC for every transition. The amount-to-milliseconds conversion is the existing one in `settings_rules.c`.
- **The watering state store (`components/watering/watering_store.c`)**, its own NVS namespace `watering`, one key per item as in ADR-008: `fault`, `warning`, `check_due`, and `run0`-`run3` for the runs (0 = empty, 1 = a run before the clock was set, otherwise its clock time in seconds). The app task saves whatever the logic marks as changed, and a new run before `pump_run_ms()` is called. After a boot, every stored run counts from boot until the clock is set; then a run with a clock time counts by its real age, and a run stored as 1 keeps counting from boot. A run made before the clock is set in the same boot is kept by uptime in RAM and rewritten with its clock time once the clock is set. At boot, a stored `check_due` sets the check one soak delay after boot; this also covers a reset during an automatic run, since the run was stored before it started. A save writes the runs first, then the flags, so a power cut between two keys leaves a counted run that never started rather than a check due for an uncounted run. A `marker` key (Phase 3 review, System ADR-011) is written after the state; if it is missing at boot while the settings marker is present, the state was lost and the logic raises the fault.
- **Calibration as a job in the app task.** `calibrate dry|wet` starts a job that takes one reading per 1 s timer event (about 0.3 s each, about 10 s in all, as now) and then applies the rules of System ADR-010. A job is refused while another runs or the pump runs, and stops with the reason if the pump starts during it. The caller gets "started" at once and the result when the job ends: the console waits for it by watching the status (`cal_done` goes up when a job ends; Phase 3 review: the first version held its caller until the end, which would have blocked the BLE task), and from Phase 5 BLE reports it in Status. The rules move out of `settings_calibrate()`, which becomes a plain store of a checked point.
- **Console commands through the app task:** `water` (manual start, the set amount), `water stop`, `ack`, and `status` (the cycle, the fault, the warning, the runs counted in the last 24 hours, and every reason automatic watering is not ready). `pump` stays a raw debug command that bypasses the logic: no daily count, no check, no log record.

**Reasoning**:
- One task owning the pump and the state means no locks around the cycle and one place where events are ordered, so "a press stops the pump" and "a start while running is refused" cannot race.
- Readings never happen while the pump runs, so a 0.3 s reading in the app task never delays a stop. Calibration in steps keeps the task free between readings, and no caller waits 10 s inside the app task.
- The press check runs in the button task because only the detector can drop the rest of that press; reading `pump_running()` there controls nothing, and the stop itself still goes through the app task.
- Keeping the logic pure, with time passed in, lets the PC tests run days of hourly readings, soak delays and reboots in milliseconds.
- One NVS key per item follows ADR-008: a power cut between two writes leaves each key valid on its own, and the run is written first, so the worst case is a run counted that never pumped.

**Alternatives considered**:
- **Keep the sampler as its own task, with a mutex around the pump and the LED**: rejected. The ordering problems move into locks, and the 200 ms polling stays.
- **Stop the pump directly in the button task**: rejected. It would be a second caller of the pump, outside the app task's ordering.
- **Store the watering state as one blob**: rejected, as for the settings (ADR-008). The four run slots and three flags are independent.
- **Keep the watering state in the `settings` namespace**: rejected. It changes on every run, while the settings change only from the Host, and keeping them apart keeps the settings marker's meaning (System ADR-010).

**Consequences**: The app task's queue length and stack are sized in task 3.6 and checked with `tasks`. Phase 4 adds the log as one more output of the logic, and Phase 5 adds BLE commands as one more event source with the same replies.

---

## ADR-010: The flash log and the clock

**Date**: 2026-12-27
**Status**: Accepted (Phase 4 brainstorm)

**Context**: System ADR-012 fixes the record layout, the kept clock and which time sets are logged. This ADR is how the firmware does it: where the code lives, how the ring buffer survives power cuts, who writes, and how it is tested.

**Decision**:
- **`components/flashlog/`** (ESP-IDF already has a component called `log`), in layers as ADR-005:
  - `flashlog_record.c`, pure: encode and decode the 16-byte record, CRC-16 (CCITT).
  - `flashlog_ring.c`, pure: the ring buffer over a small flash interface (read, write, erase a sector), so the PC tests run it on a simulated NOR flash.
  - `flashlog.c`: the `log` partition through `esp_partition_*`, a mutex, and the API: append a record (it fills in the sequence number, the time and the *unsynced* flag), read by sequence number, the oldest and newest sequence numbers.
- **Ring buffer**: the 256 KB partition is 64 sectors of 4 KB, each 256 slots of 16 bytes.
  - A sector is erased only when writing enters it. The first slot then gets a *sector header* (a record with a magic value and the sector's first sequence number), written after the erase completes. A sector without a valid header is treated as blank, so an erase cut short is redone the next time writing reaches it.
  - A record is written once into a blank slot and never rewritten. A record cut short fails its CRC and is skipped; the next record goes in the next slot.
  - **The records of a sector form a chain** (task 4.2, widened in task 4.5): the header holds the sequence number of the sector's first record, and each next record is +1. A record cut short spends its slot but not its number; a record damaged after it was written (a bit decayed) spends its slot and its number. So after k slots not taken, the next link is any number from the expected one to the expected one + k, and a damaged record loses only itself. A slot is taken only if it decodes and is such a link. The power-cut tests showed why the chain is needed: a record cut short before its CRC was written leaves the CRC bytes at 0xFFFF, and the half-written content matches that CRC 1 time in 65 536; without the chain such a record came back with a garbage sequence number, and the log would have gone on from it. Task 4.5 showed why it is a window: with an exact chain one damaged record hid the rest of its sector (up to 254 records), and in the newest sector their numbers were handed out again.
  - **A number is never used twice** (task 4.5, System ADR-012): at open, the next number skips one for each slot not taken after the newest record (it may have been a record that was damaged, and the Host may have read it already); if the sector after the newest one holds data without a valid header (the newest sector with its header damaged, whose records are then lost), one for each slot it uses; and if it has a valid header whose number follows the newest record but no record that reads (its first records damaged), it goes on from that header past those slots. The price is a gap in the numbers: of one after a write cut short at the end of the log, and of up to 256 after an erase cut short. A gap means records lost, which is what happened; the Host must not expect the numbers to follow without one.
  - **What remains** (accepted): a record cut short after its sequence number was written can come back, as the newest record, with wrong content, 1 time in 65 536 cuts. A cut has to land in the ~50 µs of a record write, about once an hour, so this is rare. A damaged header loses its sector's records (up to 255). The PC tests model a write as programmed byte by byte; a real flash page program may leave any of its bits half-done, which the chain also covers, since a sequence number with a wrong bit is not a link.
  - At boot one pass over the partition (242 ms measured with a full log, mostly the overhead of about 1 100 reads of 256 bytes) finds the newest valid record, and writing continues after the last slot in use in its sector. An empty log starts at sector 0 with sequence number 1.
  - At a wrap the oldest sector goes at once: 255 records, about ten days. Each sector is erased about once a year.
- **Writers**: any task may append; the mutex orders them, and the time is taken under it, so the times of two writers' records never run against their numbers (task 4.6). `app_main` writes the boot record (the reset reason) as soon as the log is open, so it comes first in every boot (task 4.4; the app task starts later). The app task writes the samples and the watering events (the watering logic's log entries, FW ADR-009, mapped by the pure `watering_record.c` with the raw mV taken from the reading) and the time records. The settings module writes a record for each setting it stores (one per key) and for each calibration point, after the NVS write succeeds and only if the value changed, and at boot a *settings reset* record (type 17, added in task 4.4: OVERVIEW asks for the reset in the log, and no type carried it) and a record for any setting put back to its default at load; so `settings_init()` now runs after `flashlog_init()`.
- **The clock (`components/clock/`)**: `clock_set()`, `clock_now()` (Unix seconds and whether the clock is set) and the time-set rule of System ADR-012 as a pure function (first set, or a jump over 2 s). The *set* mark is a check value in `RTC_NOINIT` memory, which survives every reset but power-on. A time set is a command to the app task (console `time set` now, BLE in Phase 5): it sets the clock, writes the record if the rule says so, and feeds `WATERING_EV_CLOCK_SET` to the watering logic.
  - **The clock's own anchor** (task 4.3): ESP-IDF carries the time across a reset on the RTC timer, which runs on the C6's internal RC oscillator (`CONFIG_RTC_CLK_SRC_INT_RC`; the NanoC6 has no 32 kHz crystal). Before `esp_restart()` a shutdown handler re-syncs it with the crystal-timed clock, but a crash or a watchdog reset skips that, and the time would come back counted on the RC oscillator over the whole uptime: about 14 min a day at 1 % error. So the *set* mark is an anchor, the time paired with the RTC timer's count (`esp_rtc_get_time_us()`), with a check value, refreshed every minute and at every set; at boot the time is the anchor's plus the RTC time since, so the RC oscillator counts at most about a minute plus the reset. The anchor is not used after a power-on reset, if its check fails, or if the RTC timer went back. The check and the restore are pure (`clock_rule.c`) and PC-tested, with a flipped bit anywhere and random memory.
  - **A time before 2026-01-01 is refused** (task 4.3): 0 means *not set* to the watering logic and 1 a run made before the clock was set, and no real set is that early; PROTOCOL.md v1 (Phase 5) carries the refusal.
- **A log that cannot be opened** (task 4.6, System ADR-012): `flashlog_init()` returns the error and `app_main` carries on; `flashlog_available()` gives the *log unavailable* flag for Status (task 5.3), appends return `ESP_ERR_INVALID_STATE` (each writer prints which record was lost, on the console only), reads return -1, and no boot record is written. `flashlog_reinit()` erases the whole partition and opens it again, only while the log is unavailable; it holds its caller (70 ms measured with a nearly empty log, longer with a full one), so in Phase 5 the BLE command runs it off the BLE host task. Opening fails only on a flash read error or a missing partition: damaged contents never stop it (task 4.5). A read error is now -1 from `flashlog_read()`, not 0, so a client paging the log can tell it from the end.
- **Console**: `log [n]` (the newest n records, decoded), `log from <seq>`, `log check`, `log reinit` (only while unavailable), `time`, `time set <unix>`; and for tests only, `log fill <n>` (n test records, to reach a wrap quickly), `log erase` and `log fail` (as if the log could not be opened). The three test commands are USB console only, never over BLE.
- **PC tests**: the simulated flash behaves like NOR (a write only clears bits, an erase sets a sector to 0xFF) and can cut the power at any byte written and part-way through an erase. The tests wrap the ring several times, cut the power at every step of a write and an erase, and check that every complete record is found again, none is invented, and sequence numbers stay in order.

**Reasoning**:
- The pure ring code over a flash interface is where the power-cut cases live, and they can only be tried exhaustively on the PC.
- A sector header written after the erase makes an interrupted erase visible without relying on the CRC of whatever the erase left behind.
- Letting the settings module write its own records keeps the setting's id and value with the code that stores them, rather than sending each change through the app task's queue.

**Alternatives considered**:
- **ESP-IDF's `esp_log` to a file or NVS for records**: rejected. Neither gives fixed records, sequence numbers or a ring over a raw partition.
- **A filesystem (LittleFS, SPIFFS)**: rejected. More code and more flash for a fixed-size append-only log, with its own wear and power-cut behaviour to trust.
- **Erasing the next sector ahead of writing**: rejected. It loses a sector's worth of capacity all the time, and an erase cut short still needs detecting.
- **Only the app task writes the log**: rejected. Every settings change would need its own command to the app task just to be logged.

**Consequences**: `settings` depends on `flashlog`. The app task's stack is checked again once it writes records. Phase 5 pages records over BLE straight from `flashlog`.

---

## ADR-011: The BLE link in firmware

**Date**: 2026-12-28
**Status**: Accepted (FW task 5.2)

**Context**: System ADR-013 and PROTOCOL.md fix who may connect and pair. This is how the firmware does it with NimBLE.

**Decision**:
- **All link state belongs to the NimBLE host task.** Other tasks post events to it (open the window, clear the bonds) and read a copy. `main/ble_app.c` joins BLE to the app: what Status says, and the blue LED. The LED counts only devices encrypted with a stored bond.
- **The pairing window switches NimBLE's security level** (`ble_hs_cfg.sm_sec_lvl`): 1 refuses every pairing request, 0 allows them. Encrypting with a stored bond is not a pairing request, so it works at both.
- **One spare bond slot**: NimBLE's store holds 5, the firmware keeps 4. The oldest bond is dropped after the fifth device has paired, so a failed pairing costs no other device its bond.
- **The order of the bonds** is kept by the firmware in NVS (`ble_bonds`), since NimBLE doesn't store when each last connected. If it is lost, only the order is lost.
- **Events are taken in any order** (`CONFIG_BT_NIMBLE_DEFER_CONN_EVENTS_UNTIL_CONNECT=n`). With NimBLE's default, a device that lost its side of the bond and paired again at once was refused, even in the window: Linux always hit this.
- **The window closes at the first new pairing** (System ADR-013): a device encrypted with a bond that is not on the firmware's bond list has just paired. NimBLE's own pairing-complete event can't be used, as it also comes when a bonded device reconnects.
- **A known device is asked to encrypt as soon as it connects**, but not during the window, when it may be pairing again.
- Pure and PC-tested: `ble_status.c` (its example message is also in the Host's tests) and `bond_list.c`.

**Alternatives considered**:
- **Let NimBLE drop the oldest bond itself**: rejected. It goes by its own order, not by last connection, and does so before the new pairing has succeeded.
- **Keep the deferred events and retry on the Host**: rejected. Every client would need the workaround.

**Consequences**: Pairing again replaces the old bond when it starts (NimBLE requires it), so a device that fails there must pair again. This can only happen inside the window.

---

## ADR-012: BLE commands and notifications

**Date**: 2026-12-28
**Status**: Accepted (FW task 5.3)

**Context**: PROTOCOL.md v1 has numbered commands answered with a code, and Status and Settings notified on every change, whoever made it.

**Decision**:
- **Commands run in a task of their own** (`ble_cmd`, `main/ble_app.c`), one at a time, up to 4 waiting; one more is answered *busy*. The NimBLE host task only queues them. Most go on to the app task (ADR-009), as the console's do. A stop command can wait behind a log reformat for a few seconds; the button and the pump's own limits do not.
- **The codes of PROTOCOL.md are the firmware's reason codes** (`ble_codes.h`): the app task returns them to the console and to BLE alike, so there is no second list to keep in step.
- **One hook for changes**: the app task calls `canopy_ble_update()` whenever it publishes its status. The host task then compares Status and Settings with what it last sent, and notifies only a real change (`ble_status_same()`). Code that changes something outside the app task calls `app_refresh()` or `app_settings_changed()`.
- **Subscriptions last for one connection.** NimBLE stores them with the bond and restores them on reconnecting. A client that then subscribes changes nothing, so NimBLE reports nothing and the first Status would not be sent. The firmware deletes the stored ones to its own characteristics when the link becomes encrypted, before NimBLE restores them. The standard *Service Changed* subscription stays.
- **The first Status and Settings go out after NimBLE has confirmed the subscription**, not from inside its callback: BlueZ drops what arrives before the confirmation (found on the board).
- **The layout number** (`GATT_LAYOUT`) goes up whenever a characteristic is added, removed or moved. At the first boot after that, the C6 tells bonded clients to look at its characteristics again. NimBLE keeps in NVS who is still to be told, but the range of handles that changed only in RAM, so the firmware sets that range at every start. Without this, a client that connected after another restart was told that nothing changed: Windows confirmed the message and kept using the 5.2 layout (found in the 5.3 Windows test).
- **An empty service closes the list.** NimBLE reports the last service as ending at handle 0xFFFF, whatever it holds. BlueZ then sees the same range after a characteristic was added, takes the service as unchanged and keeps its old list (found on the board when the Log characteristic was added). With the empty service `d38200ff` after it, our service shows its real end.
- **Looking again takes a client some seconds**, so the Host stays connected and tries again for up to 8 s when a characteristic is missing. `ble changed` on the console tells every bonded device again.
- **A change of several settings** is checked as a whole, then its keys are written in an order where every step passes the rules, automatic watering off first and on last. If the flash fails halfway, the keys already written are put back.

**Alternatives considered**:
- **Run commands in the host task**: rejected. It would wait for the app task and for flash erases, holding up every connection.
- **Each module notifies its own changes**: rejected. More calls to forget, and every module would depend on BLE.
- **Send the first Status on reconnecting instead of on subscribing**: rejected. It can arrive before the client listens.

---

## ADR-013: Log transfer in firmware

**Date**: 2026-12-28
**Status**: Accepted (FW task 5.4)

**Context**: A client can ask for the whole log, about 16 000 records, while Status, Settings and command answers must keep arriving, for it and for a second client.

**Decision**:
- **A task of its own** (`ble_log`, `main/log_transfer.c`) reads the flash and sends the batches, at a lower priority than the commands. The NimBLE host task only hands it the requests.
- **One transfer per client, a batch each in turn**, so a long fetch by one doesn't hold up the other.
- **Half of NimBLE's message buffers are kept free.** When a batch would go below that, the task waits 10 ms and tries again, so notifications and answers always find a buffer.
- **`ble_log.c` is pure and PC-tested**; its example messages and record are also in the Host's tests.
- **The % is worked out when a sample is written** (System ADR-013), in the app task, which has the reading and the calibration at hand.

**Alternatives considered**:
- **Send from the command task**: rejected. A stop command would wait for the whole transfer.
- **Send from the NimBLE host task**: rejected. Flash reads would hold up both connections.

**Consequences**: `GATT_LAYOUT` is 4: 3 added the Log characteristic, 4 the empty closing service.

---
