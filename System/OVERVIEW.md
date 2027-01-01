# Canopy: System Overview

Approved plan: 2026-12-19. The original request is in [InitialPlan.md](InitialPlan.md); the reasoning behind each choice is in [DECISIONS.md](DECISIONS.md).

## Goals

1. **Plant care:** measure soil moisture every hour, log it, and water the plant automatically when it is at or below a critical level (default 55 %, set from the Host).
2. **AC control:** send IR commands to the office AC (power, mode, temperature, fan) on request from the Host.
3. **Host:** a Windows 11 tray app that shows status, raises faults, controls watering and the AC, and shows the log.

The C6 must work fully on its own: the PC is on during work hours only.

## Hardware

| Item | Detail |
|------|--------|
| MCU board | M5Stack NanoC6: ESP32-C6FH4 (RISC-V, 160 MHz, 4 MB flash), BLE 5.3 only (no Bluetooth Classic) |
| Power | 5 V 3 A barrel supply, always on, no sleep modes. A Grove lead soldered to it feeds a Grove Y-splitter that powers both the C6 (through its Grove 5 V) and the Watering Unit ([ADR-009](DECISIONS.md)). For development the C6's red Grove wire is disconnected and the C6 runs from USB: the C6 gets 5 V from one or the other, never both |
| Watering unit | M5Stack Watering Unit (U101): capacitive moisture sensor + 5 W pump |
| AC | Electra central office unit, model unknown (its label can't be reached). A replacement remote controls it fully. The C6 sits about 4 m from the AC, aimed straight at its IR receiver (about 0°) |
| PC | Windows 11, built-in Bluetooth LE |

### NanoC6 pin map

| Function | GPIO | Notes |
|----------|------|-------|
| IR LED | 3 | Range 632 cm at 0°, 83 cm at 45°. No IR receiver on board |
| RGB LED (WS2812) data | 20 | Status LED. The board's separate power LED is not controllable |
| RGB LED power enable | 19 | Must be driven high before the RGB LED works |
| Blue LED | 7 | BLE pairing/connection indicator |
| Button | 9 | Also the boot strap pin: held at power-up it enters download mode |
| Grove white | 1 | Moisture analog output (ADC1 channel 1). Measured 1.79 V in dry air, 1.35 V in water: higher is drier, within 3.3 V |
| Grove yellow | 2 | PUMP_EN, active high. The Watering Unit has a 10 kΩ pull-down to GND, so the pump stays off while GPIO2 is undriven |
| Grove 5 V / GND | | Grove 5 V is wired straight to the board's 5 V rail (USB VBUS after a 1 A PTC fuse, no diode), so 5 V fed in through Grove powers the C6. In the final wiring the barrel supply feeds this pin through the splitter, and the pump's current goes from the splitter to the Watering Unit without passing through the C6 board ([ADR-009](DECISIONS.md)) |

There is no battery-backed RTC: the Host sets the clock on every connect. The C6 keeps a set clock across every reset except a power cut ([ADR-012](DECISIONS.md)).

## Behaviour (firmware)

### Moisture measurement and calibration
- The C6 samples the sensor **every minute** for the RGB LED and the Status %, and **every hour** for the log and the watering decision ([ADR-010](DECISIONS.md)). Each sample averages 32 ADC reads. No sample is taken while the pump runs (the reading shifts up to +19 mV); one that falls due waits until 2 s after it stops.
- Two-point linear calibration: the Host sends **Calibrate dry** and **Calibrate wet** commands, and the C6 stores its own raw reading as 0 % and 100 %. A point is the average of 10 samples taken 1 s apart, and is refused (with the reason) if they spread more than 20 mV, if the pump is running, or if dry does not read at least 100 mV above wet ([ADR-010](DECISIONS.md)). % is clamped to 0-100.
- Both points are taken in the pot's own soil, with the sensor in to its line: wet is the soil after a thorough watering, once drained; dry is the same soil when truly dry. Air and water span a much wider range than the pot uses ([ADR-010](DECISIONS.md)).
- The flash log stores the **raw** reading: the sensor voltage in calibrated millivolts, before conversion to % ([FW ADR-006](../FW/DECISIONS.md)), and next to it the % at that moment ([ADR-013](DECISIONS.md)). Calibration changes are logged as events, so the % for any record can be computed with the calibration that was active then.
- The C6 converts raw to % itself. Both the % and the raw mV go over Bluetooth; the Host shows % and gives the mV as a detail ([ADR-013](DECISIONS.md)).

### Automatic watering
- **Automatic watering On/Off:** Host setting, stored in NVS, **Off by default** ([ADR-007](DECISIONS.md)). While Off, the C6 still samples, logs and shows moisture, but never starts the pump by itself. Manual watering is not affected.
- The hourly sample runs every hour from boot, on the C6's uptime: the first decision is one hour after boot, and waterings do not shift the schedule ([ADR-011](DECISIONS.md)).
- With the switch On, watering happens only when an hourly sample is **at or below the critical level**, the watering amount has been set from the Host, and the sensor is calibrated (both dry and wet points set). Otherwise the pump never runs by itself.
- **Critical level:** Host setting, 5-95 %, default 55 %.
- After the pump stops, the C6 waits the **soak delay** (Host setting, 1-120 min, default 15 min) and takes a check sample.
  - Above critical: watering OK.
  - Still at or below critical: **fault**.
  - No valid % (sensor out of range, or not calibrated): **fault** too ([ADR-011](DECISIONS.md)).
  - The check uses the critical level in force when it is taken; the run keeps the amount it started with. Switching automatic watering Off during the soak does not cancel the check ([ADR-011](DECISIONS.md)).
  - An automatic run stopped early (button or Host) still counts toward the daily limit, but no check and no fault follow.
- **Waterings per day:** Host setting, 1-4, default 1. This is only a ceiling; it never causes watering by itself. It counts automatic runs in any rolling 24 hours, from each run's start; manual waterings don't count ([ADR-011](DECISIONS.md)).
- **Daily-limit warning:** when an hourly sample would start automatic watering but the limit is used up, the C6 raises a warning in Status and the log, and the Host shows a toast. It does not blink the LED or block anything: the C6 waters again at the first hourly sample the limit allows. It clears at the next automatic watering whose check passes, or when a fault is acknowledged.
- **Across a reboot or power cut** the C6 keeps the fault, the daily-limit warning, a check still due (taken one soak delay after boot) and the automatic runs of the last 24 hours. Until the clock is set after a power cut, every stored run counts as if it had just happened ([ADR-011](DECISIONS.md), [ADR-012](DECISIONS.md)).
- **Watering amount:** Host setting, 1-500 ml, no default. The C6 converts it to a run time with the **flow rate** (Host setting, 1.0-50.0 ml/s in 0.1 steps, default 10 ml/s as measured on the bench; the Host can calibrate it by running the pump for a fixed time and entering the ml measured).
- **Limits** ([ADR-007](DECISIONS.md)): at most **500 ml** a run, and the pump module stops any run after **75 s** whatever the settings say. A settings change that breaks either (amount above 500 ml, or amount ÷ flow rate above 75 s) is refused with the reason.
- **Settings reset:** if NVS has to be erased at boot, the C6 erases it and carries on with the defaults (automatic watering Off, no calibration, no bonds) and raises a *settings reset* flag in Status and the log ([ADR-010](DECISIONS.md)). The flag is also raised whenever the settings are found missing (lost, or a new C6).

### Fault
- Raised when the check sample after an automatic watering is still at or below critical, or when the watering state kept across a reboot is found lost while the settings are intact ([ADR-011](DECISIONS.md)).
- Sent to the Host immediately, or on the next connection.
- While active: the RGB LED blinks red at 1 Hz and automatic watering is blocked.
- Cleared by acknowledging from the Host or a short press of the C6 button.
- Manual watering is still allowed during a fault. The fault stays raised.
- Acknowledging while the soil is still dry: automatic watering resumes at the next hourly sample, if the daily limit allows. The failed run counts.

### Manual watering
- From the Host: a start command gives the set watering amount; a second command stops it early.
- From the button: a 2 s hold starts manual watering, and another press stops it.
- Needs the watering amount to be set; otherwise nothing happens.
- A start while the pump runs is refused with the reason. The Host's stop command stops any run, manual or automatic.
- No check and no fault follow a manual watering; it doesn't count toward the daily limit. A manual watering during the soak of an automatic run leaves the check at its time ([ADR-011](DECISIONS.md)).

### Button
| Gesture | Action |
|---------|--------|
| Short press | Acknowledge fault |
| Hold 2 s | Start manual watering (press again to stop) |
| Triple press | Open the BLE pairing window: until a device pairs, 1 minute at most |
| Any press while the pump runs | Stop the pump at once, on the press (manual or automatic). The press is not also an acknowledgement or part of a triple press |

Exact timing and edge cases (debounce, the 400 ms multi-press window, presses beyond three) are in [FW ADR-004](../FW/DECISIONS.md).

### LEDs
- **RGB (GPIO20):** colour interpolated from green (100 %) through yellow (80 %) to red (at or below critical). Blinks red at 1 Hz during a fault. **Steady dim white** while there is no valid %: not calibrated, or the sensor reads outside 100-3100 mV (unplugged or faulty). The fault blink takes priority.
- **Blue (GPIO7):** blinks at 2 Hz during the pairing window, steady on while any device is connected, otherwise off.

### Log
- Append-only ring buffer in its own 256 KB flash partition, about 2 years of data.
- Fixed 16-byte records: sequence number, time, data (the raw reading for a sample), type, flags, CRC ([ADR-012](DECISIONS.md)). Only the hourly and check samples are logged, not the minute readings.
- Each sample carries a status flag: *no watering needed*, *watering triggered*, *watering OK*, *watering failed (fault)*.
- Event records: manual watering start/stop, automatic run stopped early (and by whom), daily-limit warning raised and cleared, watering state lost, fault acknowledged (by Host or button), settings changed, calibration changed, boot (with the reset reason), settings reset, time set (the first set after a power cut) and time jump (a set that moves the clock more than 2 s).
- Until the clock is set after a power cut, records carry seconds since boot and an *unsynced* flag. The Host dates them from the boot's first time set. A boot that ends in another power cut before any time set stays undated: its records keep their order and spacing, and the Host shows them as a block of unknown date ([ADR-012](DECISIONS.md)).
- If the log cannot be opened at boot, the C6 carries on without it and raises a *log unavailable* flag in Status; only then can the Host reformat it, which starts it again from record 1 ([ADR-012](DECISIONS.md)).

### AC control
- The C6 does **not** store the AC state ([ADR-008](DECISIONS.md)). Every AC command from the Host carries the full desired state (power, mode, temperature, fan); the C6 encodes it into one IR frame, sends it and keeps nothing. Most AC protocols send the whole state in every frame anyway.
- There is no feedback from the AC. The Host remembers the last state it sent (across restarts) and shows it.
- Protocol: the 34-bit Electra format, decoded from the replacement remote (FW task 6.1). Every frame carries mode, fan, temperature (16-30 °C) and swing, but **power is a "switch over" bit**: the remote sends the same bit to turn the AC on and off. Whether the AC also accepts the "off" code other projects use (mode 7) is tested in FW task 6.3; that decides how on and off are sent.
- **No swing control** (Semion's call, 2027-01-01): the office AC sits above the ceiling and blows through an opening in it, so it has nothing to swing. The AC command and the Host carry no swing, and the C6 always sends it as off. The encoder keeps the bit, which only the USB console can set.
- No AC schedules in version 1. If added later, they run on the C6, which would then need to store the AC state (revisit ADR-008).

### Bluetooth LE
- GATT peripheral. The contract is in [PROTOCOL.md](PROTOCOL.md).
- Up to 2 simultaneous connections and up to 4 stored bonds (PC now, Android phone later). A fifth device replaces the bond that connected least recently ([ADR-013](DECISIONS.md)).
- Bonding without a passkey. New devices can only pair during the window opened by a triple press, which closes after one pairing or 1 minute; otherwise a connection that is not encrypted with a stored bond within 5 s is dropped, and nothing can be read or written before that ([ADR-013](DECISIONS.md)).
- Plain, documented little-endian byte layouts, so any client language (Rust, Kotlin) can implement them.

## Behaviour (Host)

- Tauri 2 + Rust, BLE via `btleplug`. Ships as a portable `Canopy.exe` with no installer (Windows 11 includes WebView2).
- Runs in the background from the system tray ([Host ADR-005](../Host/DECISIONS.md)). A left click on the icon opens a small popup by the tray; a click elsewhere or Esc closes it. Starting Canopy by hand opens it too. A right click opens a menu: Open, Log and settings, Quit. Closing a window never ends the app.
- Starting with Windows: asked on the first run, changed later with a switch in Settings.
- Tray icon:
  - **Normal:** Canopy tree-crown icon that fades from green toward yellow as moisture approaches critical (about 8 steps).
  - **Disconnected:** greyed out.
  - **Fault:** red crown with a white "!".
  - **No valid %** (not calibrated, or the sensor out of range): only the crown's outline.
  - **Tooltip:** exact values, for example "Soil 47 % · AC Cool 24 °C".
- Windows toast notification on a fault and on the daily-limit warning ([ADR-011](DECISIONS.md)), including one found on reconnect. Nothing else toasts.
- Popup: moisture status, fault acknowledge, manual watering start/stop, the automatic watering switch and the AC control panel. While disconnected it shows the last known values greyed out, with their time, and the controls are disabled.
- Window: a log viewer with a chart, settings and calibration.
- Pairs with the C6 itself, guiding the user through the triple press.
- Light or dark, following Windows.
- Sets the C6 clock on every connect.
- Keeps its own copy of the log and fetches only the new records on each connect ([ADR-013](DECISIONS.md)).
- Owns the AC state: stores the last state sent and always sends the full state.
- A command-line tool (`canopy-cli`) shares the BLE and protocol code. It is used to test the firmware before the UI exists.

## Future (out of current scope)
- Android app (possibly Tauri 2 mobile).
- AC schedules on the C6 (needs ADR-008 revisited).
- Multi-point calibration curve.
