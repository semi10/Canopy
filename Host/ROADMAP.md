# Canopy Host: Roadmap

Tauri 2 + Rust tray app and `canopy-cli`. System phases are in [System/ROADMAP.md](../System/ROADMAP.md).

## Phase 0: Setup
- [x] 0.1 Pick and pin Rust, Tauri 2 and `btleplug` versions; record as a Host ADR: Rust 1.100.1, Tauri 2.13.1, btleplug 0.13.6 (Host ADR-001)
- [x] 0.2 Cargo workspace: `canopy-proto` (layouts), `canopy-ble` (btleplug), `canopy-cli`, Tauri app: builds, tests, clippy and fmt clean on Linux; app window starts
- [x] 0.3 `canopy-cli scan` finds the C6 advertising as "Canopy" (on Linux first): found, exit 0
- [x] 0.4 Decide how Windows builds are produced (build on the Windows PC vs cross-compile) and document it: GitHub Actions (Host ADR-002); CI `Canopy.exe` opens and `canopy-cli.exe scan` finds the C6 on Windows 11

**Done when**: `canopy-cli scan` sees the C6.

## Phase 5 (with FW): CLI
- [x] 5.1 `canopy-proto` implements `System/PROTOCOL.md` v1 with round-trip tests
- [x] 5.2 CLI commands: status, settings get/set, time sync, ack, water start/stop, calibrate dry/wet, log fetch (only the new records, appended to a file; System ADR-013), refusals worded from the C6's reason codes. AC set follows in Phase 6. Done 2026-12-29 on Linux and Windows 11: every command, and on Windows the log fetch brought 2 records, then none, then exactly the 2 made by settings changes. A calibration that succeeds was tried on Linux only (FW 5.5)
- [x] 5.3 Bonding from Windows (check `btleplug` limits; fall back to WinRT if needed). Done first, with FW 5.2 and a CLI that only pairs and reads Status. Done 2026-12-28 on Windows 11: `btleplug` cannot pair, so WinRT does (Host ADR-003); `pair`, `unpair` and `status` work, and `status` still works after a power cut of the C6. With the window closed Windows reports only its general failure (status 19)

**Done when**: every FW feature can be driven from the CLI on Windows.

## Phase 7: Tray app
Brainstorm done 2026-12-30 (Host ADR-004 and ADR-005, Semion's calls). Order of work: 7.3, 7.9, 7.4 (the popup, first as an ordinary small window), 7.1, 7.2, 7.4 (settings and calibration), 7.6, 7.7, 7.8, 7.10. 7.5 joins once FW Phase 6 is done. Each is checked on Windows 11 with the C6 as it is finished.

- [x] 7.1 Design the Canopy tree-crown icon (16/20/24/32 px), about 8 green-to-yellow steps, grey and red "!" variants. Done 2027-01-01, chosen from mockups (Host ADR-006): a three-lobed crown, 8 steps, grey when disconnected, a red crown with a white "!" for a fault, and an outline while there is no valid %. Drawn in `src-tauri/src/icon.rs`; its look in the Windows taskbar is checked with 7.2
- [x] 7.2 Tray: icon states, tooltip text; left click opens the popup beside the icon (a click elsewhere or Esc closes it), right click the menu; closing a window does not end the app (Host ADR-005). Built 2027-01-01 (`tray.rs`, `popup.rs`), with single instance brought forward from 7.7, as an app that hides in the tray is easily started twice. On Linux with the real C6: the popup fits its contents, closes on Esc and when it loses the focus, a second start opens the first one, and the menu works. Windows 11 (2027-01-01): all of it passes, with the clicks on the icon, the place beside it, the tooltip and the grey icon after unplugging the C6; the moisture colours and the fault icon wait for the sensor back in the pot
- [x] 7.3 Background BLE connection with auto-reconnect and time sync on connect. From the Phase 5 review: keep trying after a failed connect (this happens on the Linux PC); reconnect on `Error::Closed`, and also when no Status has come for 3 minutes (the C6 sends one at least once a minute, except while the pump runs); connect only to a C6 this computer is paired with, passing over any other device that advertises as one; if the C6 has dropped this computer's bond, connecting only ever fails, so tell the user to unpair and pair again. Built 2026-12-30 (`canopy-ble/src/link.rs`, tried with `canopy-cli follow`): 8 PC tests with a simulated C6; on the real C6 from Linux it set the clock, fetched the log (43 records), and was back about 5 s after a restart of the C6 with the new record. Windows 11 (2026-12-30): back by itself after the C6 was unplugged (with the 2 new records) and after Bluetooth was switched off and on
- [x] 7.4 The popup (status, acknowledge, watering, automatic watering) and the window's settings and calibration (Host ADR-005): status (with the daily-limit warning, System ADR-011; and the *log unavailable* flag with an offer to reformat the log, System ADR-012), fault acknowledge, manual watering toggle, automatic watering On/Off (and why it is blocked), settings, calibration (moisture dry/wet, taken in the pot's soil: "soil just watered and drained" and "dry soil", System ADR-010; and flow: run the pump for a fixed time, enter the ml measured), watering amount in ml with the largest amount allowed (500 ml, or flow rate × 75 s if smaller; System ADR-007), and the C6's refusal reasons shown as they come. The popup's part is built in the ordinary window and passes on Windows 11 (2026-12-31), except the fault notice, which needs the sensor back in the pot. The window's Settings and Calibration tabs pass on Windows 11 (2027-01-01); a calibration point that succeeds from the app still needs the sensor powered and back in the pot. Its "last watered" line came with the log (7.6)
- [ ] 7.5 AC control panel: the Host stores the last state sent (survives restarts), shows it, and always sends the full state (System ADR-008)
- [x] 7.6 Log viewer with chart and event list, from the Host's own copy of the log (System ADR-013). Unsynced records are dated from their boot's first time set; a boot with none is shown as a block of unknown date just before the next boot, with a gap of unknown length; a log that starts again from record 1 (the C6's newest below the Host's, or the record at the Host's newest number reading differently) is kept apart as a new log (System ADR-012). Built 2027-01-01 (`canopy-proto/src/history.rs`, `src-tauri/src/log_view.rs`, `ui/src/Log.svelte`, `Chart.svelte`): a week, a month or everything; waterings and the critical level in the chart; hourly readings listed only when asked for. The chart is in % while the sensor is calibrated, until then in mV with wet at the top. The popup has a Log button and the last watering. An earlier log set aside stays as a file, not shown. On Linux with the real C6's 118 records; passes on Windows 11 (2027-01-01)
- [x] 7.7 Toast notification on a fault and on the daily-limit warning, including one found on reconnect (System ADR-011); autostart, asked on the first run, without opening the popup, with a switch in Settings, and its stored path corrected if the exe was moved. Built 2027-01-01 (`toast.rs`, `startup.rs`, Host ADR-007), with `Canopy.exe --test-toast` to see a notification without a fault; passes on Windows 11 (2027-01-01), after a fix: the popup closed by itself after a start, before the question was seen; it now stays until used, and asks without waiting for the C6. A notification from a real fault waits for the sensor back in the pot
- [ ] 7.8 Portable `Canopy.exe` build; full-day test on the office PC (Semion)
- [x] 7.9 Svelte and TypeScript set up here and in the Windows build (Host ADR-004); the first run: find the C6, guide the user through the triple press, pair. Built 2026-12-30: also offers to pair again when the C6 has dropped this computer, and says when Bluetooth is switched off. On Linux it connects to the real C6, shows live values and closes the connection on quitting. Windows 11 (2026-12-30): first pairing, a refused pairing, Bluetooth off and on, and pairing again after the C6's bonds were cleared (offered after about a minute)
- [ ] 7.10 Phase 7 architecture review

**Done when**: a full workday runs with the window closed and the icon is always correct.

## Progress

| Phase | Status | Started | Completed |
|-------|--------|---------|-----------|
| 0. Setup | Done | 2026-12-19 | 2026-12-19 |
| 5. CLI | Done | 2026-12-28 | 2026-12-29 |
| 7. Tray app | In progress | 2026-12-30 | |
