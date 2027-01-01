# Canopy: System Roadmap

System-level phases. Detailed tasks are in [FW/ROADMAP.md](../FW/ROADMAP.md) and [Host/ROADMAP.md](../Host/ROADMAP.md).

## Working principles
- Milestone-driven: every phase ends with a pass/fail check.
- Architecture first: brainstorm before each phase, architecture review at the end.
- One PR per phase. Pause for Semion at every hardware step.

## Phases

| # | Phase | Where | Done when |
|---|-------|-------|-----------|
| 0 | Setup | All | Repo, toolchains, CLAUDE.md files in place. The C6 blinks the RGB LED and advertises over BLE; `canopy-cli` sees it |
| 1 | FW hardware bring-up | FW | Moisture raw read, pump, button, both LEDs and IR LED each work from a debug console command; pump flow measured |
| 2 | Moisture model and settings | FW | Two-point calibration and all settings persist in NVS across reboots; the RGB gradient follows the reading |
| 3 | Watering logic | FW | The state machine (sample, water, soak, check, fault, acknowledge, limits) passes host-side unit tests and a test on the board with air and water standing in for dry and wet soil (the real dry-pot test moved to Phase 8, Semion's call) |
| 4 | Flash log and time | FW | Records survive power loss, wrap around correctly, and are time-stamped after Host time sync |
| 5 | BLE protocol | System + FW + Host CLI | `PROTOCOL.md` v1 written; bonding and pairing window work; every FW feature can be driven from `canopy-cli` |
| 6 | IR AC control | FW | Remote frames captured and decoded; the AC follows every command from `canopy-cli` |
| 7 | Host app | Host | Tray app with icon states, toast, controls, AC panel, log viewer and autostart; a full workday runs with the window closed |
| 8 | Integration | All | Portable `Canopy.exe` build, a real dry-pot test (the dry point in the pot's soil, the critical level from the drying curve in the log, a real automatic watering whose check passes; moved from Phase 3), whether the kept clock survives a brownout (the C6 on the barrel supply, the voltage lowered to the brownout reset; moved from FW task 4.3, Semion's call), a week-long soak test, documentation pass |

Phases 1 to 4 (FW) and the Host CLI can move in parallel once `PROTOCOL.md` has a first draft.

## Open items
- [x] AC brand and model, and the remote model (Semion): Electra central office unit; the model can't be read, and isn't needed, as the replacement remote's frames are decoded (FW task 6.1)
- [x] Capture IR frames for power, mode, temperature and fan with the logic analyzer. Done 2026-12-29 (FW task 6.1)
- [ ] Confirm where shared Claude Code skills must live so both FW and Host sessions see them

## Progress

| Phase | Status | Started | Completed |
|-------|--------|---------|-----------|
| 0. Setup | Done | 2026-12-19 | 2026-12-19 |
| 1. FW bring-up | Done | 2026-12-21 | 2026-12-26 |
| 2. Moisture model | Done | 2026-12-26 | 2026-12-26 |
| 3. Watering logic | Done | 2026-12-27 | 2026-12-27 |
| 4. Flash log and time | Done | 2026-12-27 | 2026-12-28 |
| 5. BLE protocol | Done | 2026-12-28 | 2026-12-29 |
| 6. IR AC control | In progress: waiting for the test on the real AC (FW task 6.3) | 2026-12-29 | |
| 7. Host app | In progress | 2026-12-30 | |
| 8. Integration | Not started | | |
