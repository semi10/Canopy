# Canopy: Claude Code instructions (shared by FW and Host)

Canopy = office plant watering + AC IR control. Firmware for the M5Stack NanoC6 in `FW/`, Windows tray Host in `Host/`, talking over Bluetooth LE. This file is loaded by every session started anywhere in the repo.

## Read first
- @System/OVERVIEW.md: requirements, hardware, system behaviour
- @System/DECISIONS.md: system-level ADRs
- `System/ROADMAP.md`: system phases and progress
- `System/PROTOCOL.md`: read before touching BLE code on either side
- Then the `ROADMAP.md` and `DECISIONS.md` of the part you work in (`FW/` or `Host/`).

## Working style
- Implementation first: Claude writes the code; Semion reviews it and tests on the hardware.
- Milestone-driven and architecture-first: brainstorm before each phase, architecture review at the end of each phase. Every task has a clear pass/fail check.
- One PR per phase. Stop and hand over to Semion at every step that needs the hardware (flashing, measuring, IR capture) and wait for the result before continuing.
- Ask open questions one at a time. Wait for the answer and allow follow-ups before asking the next.
- Record significant decisions as ADRs: `System/DECISIONS.md` if they affect both sides, otherwise the part's own `DECISIONS.md`.
- Keep ROADMAP checkboxes, progress tables and READMEs current as tasks complete.
- A change to the BLE contract updates `System/PROTOCOL.md`, FW and Host in the same PR.
