# Architecture Decisions Log (system level)

Decisions that affect both FW and Host. Part-specific decisions live in `FW/DECISIONS.md` and `Host/DECISIONS.md`.
Format: lightweight ADR. Each entry answers **what was decided, why, and what was rejected**.

---

## ADR-001: Firmware framework: ESP-IDF (C)

**Date**: 2026-12-19
**Status**: Accepted

**Context**: The NanoC6 (ESP32-C6) needs BLE, IR transmission, a WS2812 LED, ADC, NVS settings and a flash log. This project prioritises a working device over learning.

**Decision**: ESP-IDF in C, on FreeRTOS.

**Reasoning**: Espressif's own SDK has official drivers and examples for everything needed on the C6: NimBLE, RMT (IR), `led_strip`, ADC calibration, NVS, partition tables and OTA.

**Alternatives considered**:
- **Rust (esp-hal + embassy + trouble)**: rejected. The BLE stack matured only recently and there are fewer examples. The benefit of sharing protocol code shrinks because a future Android app won't be Rust.
- **Zephyr 4.x**: rejected. The NanoC6 board exists, but the ESP32 port trails ESP-IDF, the board is not in the 3.7 LTS used before, and IR would be fully custom.
- **Arduino core**: rejected. It is harder to structure and test, and its PlatformIO support for core 3.x lags.

---

## ADR-002: Host framework: Tauri 2 + Rust

**Date**: 2026-12-19
**Status**: Accepted

**Context**: The Windows 11 app must live in the system tray with a changing icon, show notifications, and talk BLE.

**Decision**: Tauri 2 with a Rust backend. BLE via `btleplug` (WinRT backend).

**Reasoning**: Built-in tray support (`tray-icon` feature) with runtime `set_icon` / `set_tooltip`, plus official autostart, single-instance and notification plugins. Semion knows and likes the stack. The web UI suits the log chart, and Tauri 2 can also target Android later.

**Alternatives considered**:
- **C# / .NET (WPF/WinUI)**: rejected. It is a new stack and offers no Android reuse.
- **Rust + egui**: rejected. The UI is plainer and tray integration is fiddlier.
- **Python, Electron**: rejected. Packaging is poor (Python) and memory use is heavy (Electron).

**Consequences**: Tray events and tooltips don't work on Linux, so tray behaviour must be tested on Windows. `btleplug` has limited pairing control, which may need direct WinRT calls.

---

## ADR-003: Repository layout: one monorepo, root CLAUDE.md importing System docs

**Date**: 2026-12-19
**Status**: Accepted

**Decision**: One git repository `Canopy/` with `System/`, `FW/` and `Host/`, pushed to a private GitHub repository. A root `CLAUDE.md` imports the shared System docs.

**Reasoning**: A protocol change touches FW, Host and `PROTOCOL.md` together, and one commit keeps them in step. Claude Code loads `CLAUDE.md` from the start folder and its parents, never from siblings. A root file is therefore the only way every FW and Host session sees the shared context.

**Alternatives considered**:
- **Three repos**: rejected. Protocol changes would need coordinated commits across repositories.
- **`System/CLAUDE.md` alone**: rejected. It would never be loaded from `FW/` or `Host/`.

---

## ADR-004: Link: Bluetooth LE GATT, bonding with a button-opened pairing window

**Date**: 2026-12-19
**Status**: Accepted; ADR-013 says how unknown devices are kept out and how bonds are managed

**Context**: The ESP32-C6 has no Bluetooth Classic. In an office, anyone with a BLE app could otherwise run the pump or change the AC. No Wi-Fi is used.

**Decision**: A custom GATT service. Only bonded devices may connect. A triple press on the C6 button opens a 1-minute pairing window, with no passkey. Up to 2 simultaneous connections and several stored bonds. The blue LED blinks at 2 Hz during the window and stays steady on while connected.

**Reasoning**: The C6 has no screen, so a physical button press proves presence without a passkey to remember. Two connections leave room for the planned Android app.

**Alternatives considered**:
- **Fixed passkey**: rejected. It is something extra to remember, and it is baked into the firmware.
- **No protection**: rejected. Anyone nearby could control the device.
- **Wi-Fi + SNTP for time**: rejected. Office network policy, and Host time sync is enough.

---

## ADR-005: Protocol encoding: plain documented little-endian layouts

**Date**: 2026-12-19
**Status**: Accepted

**Decision**: Every characteristic and message is a fixed, versioned, little-endian byte layout documented in `PROTOCOL.md`. There is no language-specific serialization (postcard, protobuf).

**Reasoning**: The firmware is C, the Host is Rust, and a future Android app may be Kotlin. Plain layouts are trivial in all three.

---

## ADR-006: Log and calibration: raw readings in flash, % computed by the C6

**Date**: 2026-12-19
**Status**: Accepted, amended by ADR-013 (2026-12-28): raw mV also goes over BLE, and each log sample stores its %

**Decision**: The append-only flash log stores raw readings (the sensor voltage before conversion to %; calibrated millivolts per FW ADR-006) plus calibration-change events. The C6 converts raw to % using the calibration active when each record was made, and sends **only %** over BLE. Two-point linear calibration (dry = 0 %, wet = 100 %). Raw values are visible only on the USB debug console.

**Reasoning**: History is never locked to an old scale. Records stay small. All clients (PC, future phone) display % with no calibration logic.

**Alternatives considered**:
- **Store % only**: rejected. Recalibration would leave history on mixed scales.
- **Send raw and let clients convert**: rejected. Every client would have to reimplement the conversion.
- **Reference-sensor curve fit**: deferred. Precision isn't critical. Raw storage keeps it possible later.

---

## ADR-007: Watering safety rules

**Date**: 2026-12-19, amended 2026-12-22 and 2026-12-26 (three times)
**Status**: Accepted

**Decision**:
- Automatic watering has an **On/Off switch**, a Host setting stored in NVS. It is **Off by default**, including after an NVS erase.
- With the switch On, the C6 waters only when a sample is at or below critical **and** the watering amount has been set from the Host **and** both calibration points (dry and wet) are set. Without calibration there is no valid %, so nothing is compared against critical.
- The critical level defaults to **55 %** until the Host changes it.
- The switch, the calibration rule and the 55 % default were added on 2026-12-22 (Semion's call). Originally the critical level also had to be set from the Host, and there was no switch.
- Check sample after a configurable soak delay (default 15 min). If still at or below critical, raise a fault, which blocks automatic watering.
- Waterings per day: Host setting, default 1, firmware ceiling 4. This is only a ceiling.
- **Limits per run** (amended 2026-12-26, Semion's call): the watering amount is at most **500 ml**, checked by the settings; the pump module stops any run after **75 s** whatever the settings say (500 ml at the measured 10 ml/s takes 50 s; 75 s covers 500 ml down to 6.7 ml/s). A settings change that breaks either limit is refused with the reason, so stored settings always fit together.
  *Alternatives considered: 60 s cap (the original, replaced); 2 L, a bottle's worth (too much for a pot in one run).*
- **Watering amount in ml** (amended 2026-12-26, Semion's call): the user sets how much water a run gives, not how long it lasts. A **flow rate** setting (ml/s, default 10, the bench measurement) converts it to a run time on the C6, so every client and the button work in ml without their own conversion. The flow rate changes with lift height, tubing and tank level, so the Host offers a flow calibration (run the pump for a fixed time, enter the ml measured). The 75 s backstop is in the pump module, which cannot measure ml, so a wrong flow rate can never lengthen a run past it; the Host shows the largest amount allowed (500 ml, or flow rate × 75 s if smaller).
- Manual watering is allowed during a fault.

**Reasoning**: The fault rule covers an empty tank or a sensor pulled out of the soil. The caps keep a bad setting or a sensor failure from flooding the office. The watering amount has no safe default, so it stays the setting that arms automatic watering; a sensible critical default saves a step during setup. The Off-by-default switch means a fresh or erased C6 never waters on its own until someone turns it on deliberately; it does not affect manual watering.

---

## ADR-008: AC state is owned by the Host, not stored on the C6

**Date**: 2026-12-19
**Status**: Accepted (changes the approved plan, which kept the AC state in the C6's NVS)

**Context**: There is no feedback from the AC, so "the current AC state" is only ever the last state someone sent. It has to live somewhere so the UI can show it and so a change (for example "temperature +1") can be sent as a full frame.

**Decision**: The C6 does not remember the AC state, neither in NVS nor as something clients can read back. Every AC command carries the full desired state (power, mode, temperature, fan). The C6 encodes it into one IR frame, sends it, and keeps nothing. The Host stores the last state it sent, persists it across restarts, and shows it.

**Reasoning** (Semion's call): the AC is controlled only from the Host, so the Host is the natural owner. The C6 stays stateless for the AC: no NVS writes on every AC change and nothing to keep in step between the C6 and the Host.

**Alternatives considered**:
- **C6 stores the state in NVS** (the original plan): rejected by Semion.
- **C6 keeps it in RAM only, readable over BLE**: not chosen. It is still state on the C6, and it is lost on reboot anyway.

**Consequences**:
- The `Status` characteristic carries no AC state. The AC command always carries the full state.
- Each client knows only what it sent itself. When the Android app arrives, it will not see a change made from the PC (and vice versa), unless that is addressed then.
- AC schedules on the C6 (future) would need the state on the C6 again; revisit this ADR then.

---

## ADR-009: Power: one 5 V barrel supply through Grove to the C6 and the Watering Unit

**Date**: 2026-12-26
**Status**: Accepted (changes the approved plan, which fed the C6 over USB-C and the Watering Unit's 5 V separately)

**Context**: The 5 W pump draws 0.51 A (peak 0.52 A, FW task 1.5), more than the NanoC6's Grove 5 V should pass from USB. The NanoC6 schematic (v0.0.1) shows the USB-C VBUS passing a 6 V/1 A PTC fuse (F1) to the board's 5 V rail; the Grove 5 V pin, the 3.3 V LDO (BL8075) and a 5 V TVS (D6) sit directly on that rail. There is no diode between USB VBUS and Grove 5 V.

**Decision** (Semion's call): A 5 V 3 A barrel supply with a soldered Grove lead feeds a Grove Y-splitter. The splitter powers the C6 through its Grove 5 V and the Watering Unit directly; the signal wires (moisture, PUMP_EN) and GND are shared through the splitter. For development the C6's red Grove wire is disconnected and the C6 runs from the PC over an ordinary USB cable; the Watering Unit still runs from the barrel supply through the splitter, with GND and the signals shared. The rule: **the C6 gets 5 V from its red Grove wire or from USB, never both.**

**Reasoning**: One supply and one connector, and the pump's current goes from the splitter straight to the Watering Unit without passing through the C6 board or its fuse. Grove 5 V feeds the same rail as USB, so the C6 runs normally from it.

**Alternatives considered**:
- **USB supply to the C6 plus the TypeC2Grove unit (U151) for the Watering Unit**: works (its input port passes signals and GND but not 5 V), but needs a two-port supply or a USB Y-cable.
- **C6 over USB, pump through the C6's Grove 5 V**: rejected, too much current through the C6's 1 A PTC and USB connector.

**Consequences**:
- **Never connect USB to the C6 while its red Grove wire is connected.** The barrel supply would be tied to the PC's USB 5 V through F1, and with the supply off the PC would power the pump through the C6. A data-only cable, a taped VBUS contact or a USB isolator also avoid this, but lifting the red wire is the simplest (Semion's call).
- In the development setup, plug in USB before switching the barrel supply on and switch it off before unplugging USB, so the sensor's output never feeds an unpowered C6.
- The supply must be a regulated 5 V: the LDO and the TVS on the 5 V rail are not rated for 9 or 12 V.
- The pump's return current still flows in the Watering Unit's GND wire, so its ground sits slightly above the C6's while pumping and the moisture reading shifts (+18 mV measured on the bench). Moisture is never sampled while the pump runs (Phase 3).
- To force download mode, hold the button while powering up, whichever supply is used.

---

## ADR-010: Settings, calibration and sampling rules

**Date**: 2026-12-26, amended the same day (calibration in the pot's soil, FW task 2.4; the settings marker, Phase 2 review)
**Status**: Accepted (Phase 2 brainstorm, each point Semion's call)

**Context**: Phase 2 stores the settings and the calibration on the C6 and turns readings into %. The Host (Phase 5 and 7) shows and edits them, so both sides need the same ranges, refusal rules and states.

**Decision**:
- **Ranges and defaults.** A value outside its range is refused when set and falls back to its default when loaded.

  | Setting | Range | Default |
  |---|---|---|
  | Automatic watering | on/off | off (ADR-007) |
  | Critical level | 5-95 % | 55 % |
  | Watering amount | 1-500 ml, and amount ÷ flow rate ≤ 75 s | unset (blocks automatic watering) |
  | Flow rate | 1.0-50.0 ml/s in 0.1 steps | 10.0 ml/s |
  | Soak delay | 1-120 min | 15 min |
  | Waterings per day | 1-4 | 1 |
  | Calibration dry / wet | 100-3100 mV each | unset (blocks automatic watering) |

- **Calibration point:** the average of 10 samples taken 1 s apart (each sample is already a trimmed mean of 32 ADC reads). Refused, with the reason, if the samples spread more than 20 mV, if the pump is running, or if dry does not read at least 100 mV above wet (the U101 reads higher when drier). Either point can be redone at any time; % exists only when both are set and pass. % is clamped to 0-100.
- **Calibrate in the pot's own soil** (amended in FW task 2.4, Semion's call), with the sensor pushed in to its line and the soil pressed firmly around it: **wet** (100 %) is the soil after a thorough watering, once it has drained; **dry** (0 %) is the same soil when it is truly dry. Measured on the bench: 1776 mV in air, 1333 mV in water, and the pot a few hours after a thorough watering 1645 mV, only 30 % on the air/water scale. Seating the sensor properly moved that reading by 60 mV, so moving the sensor means calibrating again.
- **Sampling:** every minute for the RGB LED and the Status %, every hour for the log and the watering decision. No sample while the pump runs; a due one waits until 2 s after it stops.
- **No valid %** (not calibrated, or a reading outside 100-3100 mV): the RGB LED shows steady dim white, Status says why, and automatic watering is blocked. The fault blink takes priority.
- **NVS erase at boot** (format change, or NVS full or corrupted): erase and carry on with the defaults, and raise a *settings reset* flag in Status and the log so the Host can prompt to re-send the settings and recalibrate. Bonds are lost too, so clients pair again.
- **Settings marker** (Phase 2 review, Semion's call): NVS also drops corrupt pages by itself without reporting an error, so the C6 keeps a marker key next to the settings. If it is missing at boot, the settings were lost or never set, and the *settings reset* flag is raised too. A new C6 therefore starts with the flag raised, which is right: its settings must be sent as well.

**Reasoning**: Ranges catch typing mistakes (0 % or 100 % critical, a flow rate a hundred times off). Refusing a change keeps the stored settings meaning what they say, rather than silently watering less. Averaging over 10 s and the spread check catch a sensor that is still settling or being moved. Minute samples cost 0.32 s of ADC time and keep the LED current after a watering, while hourly logging and decisions keep the watering behaviour as planned. White is outside the gradient and is not a blink, so it reads as "waiting for setup" rather than "broken". After an erase, automatic watering is Off, so carrying on is safe, and the device stays reachable from the Host.

**Alternatives considered**:
- **Accept an amount the time limit cannot deliver and cap the run**: rejected. The plant would quietly get less water than set.
- **Hourly sampling only**: rejected. The LED and Status would lag by up to an hour.
- **LED off, or a slow blue/purple pulse, before calibration**: rejected. Off looks like no power; a pulse looks like a fault.
- **Don't erase NVS; run on RAM defaults and blink an error**: rejected. The C6 could not be controlled from the Host until someone erased it over USB.
- **Calibrate in air (dry) and water (wet)**: easy to repeat and independent of how the sensor sits, but rejected. The pot would use only about 0-30 % of the scale, so the 55 % critical default would mean nothing, and a just-watered pot would read 30 %.

**Consequences**: PROTOCOL.md v1 (Phase 5) carries these ranges, the refusal reasons, the *settings reset* flag and the "no valid %" reasons in Status. The Host's calibration steps ask for "soil just watered and drained" and "dry soil", not water and air. The dry point can only be taken once the pot has dried out, so until then there is no valid % and automatic watering stays blocked. If the dry soil reads less than 100 mV above the wet point, the C6 refuses it and this rule is revisited.

---

## ADR-011: Watering cycle rules

**Date**: 2026-12-27, amended the same day (a lost watering state, Phase 3 review)
**Status**: Accepted (Phase 3 brainstorm and review, each point Semion's call)

**Context**: ADR-007 sets the safety rules and OVERVIEW the basic cycle (hourly reading, water, soak, check, fault). Phase 3 implements the cycle, which left open what happens at the daily limit, what "a day" is, what survives a reboot, when the hourly reading falls, and how manual watering, the button and setting changes fit around an automatic run. The Host shows the results, so both sides need the same rules.

**Decision**:
- **Daily limit reached while still dry: a daily-limit warning that doesn't block.** When an hourly reading would start automatic watering but the limit is used up, the C6 raises a *daily-limit warning*: a Status flag and a Host toast, but no red blink, and it does not block automatic watering. The C6 waters again at the first hourly reading the limit allows. The warning clears at the next automatic watering whose check passes, or when a fault is acknowledged.
- **"A day" is a rolling 24 hours:** at most *waterings per day* automatic runs in any 24 hours, counted from each run's start. No clock is needed, and there is no midnight edge.
- **Only automatic runs count toward the limit.** Manual watering (Host or button) has no limit of its own beyond the per-run caps of ADR-007 (the watering amount, 500 ml, 75 s).
- **Kept across a reboot or power cut** (in NVS): the fault, the daily-limit warning, a check still due, and the automatic runs of the last 24 hours.
  - A check still due when the C6 restarts is taken one soak delay after boot, so the fault rule still applies.
  - Each run is stored with the clock time once the clock is set. Until the clock is set after a boot, every stored run counts as if it had just happened (this can delay watering, never add a run); once it is set, the real ages are used. Since ADR-012 the C6 keeps a set clock across every reset except a power cut, so this applies after a power cut only.
  - Each run is stored **before** the pump starts, so a reset caused by the pump can never add an extra run.
  - **A lost watering state raises the fault** (Phase 3 review, Semion's call). NVS can drop a corrupt page without reporting it, so the C6 keeps a marker next to the watering state, as for the settings (ADR-010). If the marker is missing at boot while the settings are intact, what was lost may have been a fault, a check due or the day's runs: the C6 raises the fault and logs *watering state lost*, and automatic watering waits for an acknowledgement. A new C6 or an erased NVS raises the *settings reset* flag instead (automatic watering is Off then). *Alternative considered: accept the loss, since the next failed check raises the fault again; rejected, as it can cost up to a day's runs on an empty tank and a reset limit.*
- **The hourly reading runs every hour from boot**, on the C6's uptime. The first decision is one hour after boot; waterings and checks do not shift the schedule.
- **Edge cases:**
  1. A manual watering during the soak of an automatic run keeps the check at its time. A check due while the pump runs waits until 2 s after the stop, like any reading.
  2. A button press while the pump runs (manual or automatic) stops it at once, on the press. That press is not also taken as an acknowledgement or as part of a triple press.
  3. An automatic run stopped early (button or Host) still counts toward the limit. No check and no fault follow. The log says who stopped it.
  4. No check and no fault after a manual watering.
  5. A start while the pump runs is refused with the reason. The Host's stop command stops any run, manual or automatic.
  6. Acknowledging a fault while the soil is still dry: automatic watering resumes at the next hourly reading, if the limit allows. The failed run counts, so with 1 a day the next try is at least 24 hours after it.
  7. A setting changed during a run or a soak: the run keeps the amount it started with; the check uses the critical level in force at check time. Switching automatic watering Off does not cancel a check still due: it is taken, and can raise the fault, as usual.
  8. The daily-limit warning clears at the next automatic watering whose check passes, or when a fault is acknowledged.
  9. A check reading with no valid % (the sensor reads outside 100-3100 mV, or a calibration point was cleared during the soak) raises the fault, as a check at or below critical does.

**Reasoning**:
- A fault at the daily limit would be a false alarm (the run worked, the soil dried again), and since a fault blocks automatic watering until acknowledged, one raised on a Friday evening would leave the plant dry all weekend. Staying quiet would hide that the amount or the limit is too low. The warning tells the user without making the plant wait for them.
- A rolling 24 hours works the same whether or not the clock is set, which after a power cut may be a whole weekend, and it is the stricter reading of "per day".
- The limit guards against the C6 watering on its own over and over (a sensor stuck dry or pulled out). Someone watering on purpose is not that danger, and counting manual runs would block automatic watering after a morning top-up.
- Forgetting the fault on reboot would resume watering on an empty tank; forgetting the check would let a failed watering pass; forgetting the runs would reset the limit on every reboot, the worst case being a pump start that resets the C6.
- Hourly from boot needs no clock, and the C6 never waters right after being plugged in.
- The button is the quickest way to stop water at the pot, so it acts on the press, not 0.4 s after the multi-press window.
- The switch only decides whether the C6 *starts* a run. Once the water has gone in, the check tells whether it worked, and cancelling it would hide a failed watering whenever the switch happens to be flipped during the soak.
- A check that cannot be compared must not pass: a sensor pulled out of the pot is one of the cases the fault exists for (ADR-007), and skipping the check would let a failed watering go unnoticed.

**Alternatives considered**:
- **At the daily limit, wait silently** (Status and log only): rejected, too quiet. **Raise a regular fault**: rejected, a false alarm that blocks the next day's watering.
- **Calendar day:** rejected. It needs the clock and the time zone, and a rolling fallback anyway until the clock is set.
- **Manual runs count:** rejected (above).
- **Keep only the fault across a reboot:** rejected. A reboot would reset the limit and lose the check.
- **Hourly reading on the clock hour:** rejected. Tidier log times, but the schedule jumps when the clock is set, and the uptime schedule is still needed before that.

**Consequences**: The Host toasts on the daily-limit warning as well as on a fault (OVERVIEW said toasts were fault-only). Status gains the warning flag and "daily limit reached" as a reason automatic watering is waiting. The log gets the warning and the early stop (with who stopped it) as events. After a power cut with no Host, a stored run keeps counting until 24 hours after boot, so automatic watering may wait that long.

---

## ADR-012: Log records and time

**Date**: 2026-12-27, amended the same day (FW task 4.3: the measured clock, the 2026 bound, the brownout moved to Phase 8) and 2026-12-28 (FW task 4.6: a log that cannot be opened)
**Status**: Accepted (Phase 4 brainstorm; the kept clock and the time-set rule are Semion's calls)

**Context**: Phase 4 writes the flash log (OVERVIEW, Log) and gives the C6 a clock. There is no battery-backed RTC, and the Host sets the clock when it connects, which may be several times a day or not for days. The Host reads the log over BLE (Phase 5) and shows it (Phase 7), so both sides need the same record layout and the same rules for records made before the clock was set.

**Decision**:
- **One fixed 16-byte record**, little-endian: sequence number (u32, never reused, not even across a wrap), time (u32), data (u32, depends on the type), type (u8), flags (u8), CRC-16 (u16) over the other 14 bytes. The layout is drafted in PROTOCOL.md and fixed in FW task 4.1.
  - *Time* is Unix seconds UTC once the clock is set. Before that it is seconds since boot, with the *unsynced* flag.
  - *Data* holds the raw reading in mV for a sample (ADR-006), the setting and its new value for a settings change, the point in mV and dry or wet for a calibration change, who acted (button, Host, console) for an acknowledgement or a manual watering, the reset reason for a boot, and the uptime or the correction for a time set (below).
  - Only the hourly and check samples are logged, with their status flag; minute readings are not (ADR-010).
  - 256 KB holds about 16 000 records: about 1.8 years of hourly samples with their events.
- **The C6 keeps a set clock across every reset except a power cut** (Semion's call). ESP-IDF's system clock runs on the RTC timer, which survives every reset but power-on: `restart`, a crash, the watchdog. The C6 marks the clock as set in memory that survives a reset, with a check value; after a power-on the check fails and the clock counts as unset. Measured in FW task 4.3: kept across `restart`, a panic and a USB reset to within about 13 ms, and unset after unplugging USB. FW ADR-010 has how (an anchor refreshed every minute, since the RTC timer runs on the C6's internal RC oscillator). Whether a brownout keeps it is measured in System Phase 8 (moved from FW task 4.3, Semion's call); either way the check value decides, so no code depends on the answer.
- **A time set before 2026-01-01 is refused** (FW task 4.3): no real set is that early, and the watering state uses 0 and 1 as "not set" and "before the clock was set". PROTOCOL.md v1 (Phase 5) carries the refusal.
- **Which time sets are logged** (Semion's call): a *time set* record when the clock goes from unset to set (its data: the uptime at that moment), and a *time jump* record when a set moves the clock by more than 2 s (its data: the correction in seconds). Every other set adjusts the clock silently. The clock drifts under 1 s a day (±10 ppm), and the Host sets it on every connect.
- **How the Host dates unsynced records**: every boot writes a *boot* record. Within one boot, a later *time set* record gives the clock at boot (its time minus its uptime), and every unsynced record of that boot is dated from it, to the second. A boot that ends (a power cut) before any time set stays **undated**: its records keep their order (sequence numbers) and their exact spacing (seconds since boot), but nothing ties them to the calendar, and the length of the power cut that followed is unknown. The Host shows such a block just before the next boot, marked "date unknown, gap of unknown length". It can only bound it from below: it started after the last dated record before it.
- **A log that cannot be opened** (FW task 4.6, Semion's call): if the log partition cannot be read at boot, the C6 carries on without the log. Watering, the LEDs and BLE work as usual, records are not written, and Status raises a *log unavailable* flag. While the flag is raised, the Host offers to reformat the log: the C6 erases the log partition and starts it again from record 1, its old records lost. The C6 refuses the reformat while the log is available, so the log can never be wiped from a client in normal use. *Alternative considered: stop and restart, as an unreadable flash means a broken C6; rejected, as the C6 would look dead (no LEDs, no BLE) and stop watering over what only the log needs.*
- **A log that starts again from record 1** (a reformat, a new C6, or a full flash erase over USB): the Host treats it as a new log when the C6's newest record is below the newest it has, or the record at that number reads differently, and keeps the old records apart.

**Reasoning**:
- A fixed record is trivial to page over BLE and to read in any language (ADR-005), and a sequence number orders records whatever their time says.
- Keeping the clock means a crash or a `restart` no longer makes the log and the daily limit lose the time; only a real power cut does.
- Logging every set would spend about a quarter of the log in a year on connects; only the first set of a boot is needed to date its records, and a jump over 2 s is worth seeing (a wrong PC clock).
- Without a battery-backed clock nothing can date a boot that never met the Host. Such a boot needs a power cut during a stretch without the Host, at most a weekend or a holiday, since the PC connects every workday.

**Alternatives considered**:
- **Log every time set**: rejected (capacity, above).
- **Always unsynced after any reset**: rejected. A crash would lose the time and make the stored runs count as new for up to a day (ADR-011).
- **Log the minute readings**: rejected (ADR-010); the log keeps the hourly decisions.
- **A battery-backed RTC module**: out of scope; the hardware has none (OVERVIEW).

**Consequences**: ADR-011 is amended: stored runs count from boot only when the clock is unset, which is after a power cut. The Host log viewer (Host task 7.6) dates records as above and shows undated blocks. PROTOCOL.md v1 (Phase 5) carries the record layout, the log paging, the *log unavailable* flag and the reformat command. The Host sends a time set on a whole second, since the time goes in whole seconds.

---

## ADR-013: Bluetooth access, results and log transfer

**Date**: 2026-12-28
**Status**: Accepted (Phase 5 brainstorm; the six main points are Semion's calls), amended the same day (FW task 5.2: the window closes after one pairing)

**Context**: ADR-004 and ADR-005 chose a bonded GATT link with plain byte layouts. Phase 5 writes PROTOCOL.md v1, which left open what the C6 sends as moisture, how bonds are managed, how unknown devices are kept out, how a command is answered and how the log is transferred.

**Decision**:
- **Moisture goes over BLE as % and as raw mV**, in Status and in log samples (amends ADR-006). The C6 still converts, so no client needs calibration logic. The Host shows % and gives the mV only as a detail.
- **Each log sample also stores its % when it is written**: *data* holds the mV in bytes 0-1, the % in byte 2, and in byte 3 whether that % is valid. A record is therefore the same 16 bytes in flash and over BLE. Samples written before this change have 0 in byte 3 and read as "no %".
- **Bonds**: the C6 keeps up to 4. Pairing a fifth device drops the bond that connected least recently, never one that is connected. A USB console command clears them all; the Host does not manage bonds.
- **Unknown devices**: any device can open a connection, but nothing can be read, written or subscribed to until the link is encrypted with a stored bond. Outside the pairing window, a connection not encrypted within 5 s is dropped. During the window a device has until the window closes to finish pairing.
- **One pairing per triple press** (FW task 5.2, Semion's call): the window closes as soon as a device has paired, or after 1 minute. The blue LED then goes from blinking to steady on, which shows that it worked, and nobody else can pair in the time left. A bonded device that only reconnects doesn't close it. *Alternative considered: keep the full minute; rejected, the LED kept blinking after a success.*
- **Command results**: every command and settings change carries a number chosen by the client. The C6 answers that client only, with the number, OK or a reason code, and the limit involved if there is one. The Host words the reasons; the codes are listed in PROTOCOL.md. For a job that takes time (a calibration) OK means it started, and its result arrives in Status.
- **Log transfer**: a client asks for records from a sequence number on, and the C6 sends them in batches sized to the connection. The Host keeps its own copy: on each connect it fetches only the records it lacks and appends them. A log that starts again is kept apart (ADR-012).
- **Order of work**: PROTOCOL.md v1, then pairing with a minimal Status, tested from Windows before anything else is built on it. One PR for the phase.

**Reasoning**:
- Until the dry point is set there is no valid %, so % alone would hide the drying pot during the very days it needs watching for the dry-pot test (System Phase 8).
- Storing the % avoids searching back for the calibration that applied to an old sample, whose record may already have been overwritten. The raw mV stays in flash, so ADR-006's reason for it holds.
- Requiring encryption protects every value whatever address a device uses. A stranger can hold one of the two connections for up to 5 s at a time, but learns and controls nothing.
- Codes let the Host react to a reason and word it for its user.
- Pairing from Windows is the biggest unknown (`btleplug` has limited pairing control, ADR-002).

**Alternatives considered**:
- **% only over BLE** (ADR-006 as it was): rejected, the drying curve could only be read over USB.
- **The Host lists and removes bonds**: rejected, more protocol and UI, and any bonded device could remove another. **Refuse a fifth device**: rejected, a replaced PC could need a USB cable first.
- **Block unknown addresses at the radio**, alone or as well: rejected. Phones change their address, so a failure to recognise one would lock out a bonded phone.
- **Results as text**: rejected, longer messages and wording fixed in the firmware. **As a Bluetooth write error**: rejected, no room for details, and the Windows library may not pass it on.
- **Fetch the log only when it is viewed**: rejected, slow to open, empty while disconnected, and overwritten records are lost.
- **Test Windows last**: rejected, a pairing problem would show up after everything was built on it.

**Consequences**: A lost phone stays bonded until it is replaced or the bonds are cleared over USB. The firmware needs its own record of when each bond last connected.

---

## ADR Template (copy for new entries)

```markdown
## ADR-NNN: [Title]

**Date**: YYYY-MM-DD
**Status**: Proposed | Accepted | Superseded by ADR-XXX

**Context**: What problem or choice prompted this decision?

**Decision**: What was decided.

**Reasoning**: Why this option.

**Alternatives considered**:
- **Option X**: rejected because ...

**Consequences**: What this decision makes easier or harder going forward.
```
