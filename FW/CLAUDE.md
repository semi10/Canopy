# Canopy FW: Claude Code instructions

ESP-IDF (C) firmware for the M5Stack NanoC6. The shared context (`../CLAUDE.md`, `System/`) is loaded automatically.

At the start of every conversation also read:
- `FW/ROADMAP.md`: FW phases, tasks, progress table
- `FW/DECISIONS.md`: FW-specific ADRs

## FW rules
- Pin map and behaviour come from `System/OVERVIEW.md`. Don't invent pins or behaviour; ask.
- Keep hardware access behind small modules (moisture, pump, leds, button, ir, log, ble) so the watering logic can be unit-tested on the host.
- BLE layouts must match `System/PROTOCOL.md` exactly.
- Keep `FW/README.md` current with build, flash and monitor steps.
- Flashing, measuring and IR capture are Semion's steps: stop, say exactly what to do and what result to report, then wait.
