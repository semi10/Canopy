# Canopy Host: Claude Code instructions

Tauri 2 + Rust Windows 11 tray app, plus the `canopy-cli` test tool. The shared context (`../CLAUDE.md`, `System/`) is loaded automatically.

At the start of every conversation also read:
- `Host/ROADMAP.md`: Host phases, tasks, progress table
- `Host/DECISIONS.md`: Host-specific ADRs

## Host rules
- BLE and protocol code lives in a shared Rust crate used by both `canopy-cli` and the Tauri app.
- Protocol layouts must match `System/PROTOCOL.md` exactly.
- Development happens on Linux; tray behaviour (icon, tooltip, events) must be verified on Windows 11. Say so when a change needs a Windows check.
- Ships as a portable `Canopy.exe` (no installer).
- Keep `Host/README.md` current with build and run steps.
