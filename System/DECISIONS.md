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
**Status**: Accepted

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
**Status**: Accepted

**Decision**: The append-only flash log stores raw readings (the sensor voltage before conversion to %; calibrated millivolts per FW ADR-006) plus calibration-change events. The C6 converts raw to % using the calibration active when each record was made, and sends **only %** over BLE. Two-point linear calibration (dry = 0 %, wet = 100 %). Raw values are visible only on the USB debug console.

**Reasoning**: History is never locked to an old scale. Records stay small. All clients (PC, future phone) display % with no calibration logic.

**Alternatives considered**:
- **Store % only**: rejected. Recalibration would leave history on mixed scales.
- **Send raw and let clients convert**: rejected. Every client would have to reimplement the conversion.
- **Reference-sensor curve fit**: deferred. Precision isn't critical. Raw storage keeps it possible later.

---

## ADR-007: Watering safety rules

**Date**: 2026-12-19, amended 2026-12-22 and 2026-12-26
**Status**: Accepted

**Decision**:
- Automatic watering has an **On/Off switch**, a Host setting stored in NVS. It is **Off by default**, including after an NVS erase.
- With the switch On, the C6 waters only when a sample is at or below critical **and** the pump run time has been set from the Host **and** both calibration points (dry and wet) are set. Without calibration there is no valid %, so nothing is compared against critical.
- The critical level defaults to **55 %** until the Host changes it.
- The switch, the calibration rule and the 55 % default were added on 2026-12-22 (Semion's call). Originally the critical level also had to be set from the Host, and there was no switch.
- Check sample after a configurable soak delay (default 15 min). If still at or below critical, raise a fault, which blocks automatic watering.
- Waterings per day: Host setting, default 1, firmware ceiling 4. This is only a ceiling.
- Pump run time: 60 s cap per run. The pump measured 10 ml/s (300 ml in 30 s, 2026-12-26), so a run moves at most 600 ml; the cap stays at 60 s (Semion's call) and the Host's pump run time setting picks the actual amount.
- Manual watering is allowed during a fault.

**Reasoning**: The fault rule covers an empty tank or a sensor pulled out of the soil. The caps keep a bad setting or a sensor failure from flooding the office. The pump run time has no safe default, so it stays the setting that arms automatic watering; a sensible critical default saves a step during setup. The Off-by-default switch means a fresh or erased C6 never waters on its own until someone turns it on deliberately; it does not affect manual watering.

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
