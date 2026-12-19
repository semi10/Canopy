# Canopy

Office plant care and AC control.

- **FW/**: ESP-IDF firmware for the M5Stack NanoC6 ("C6"). It monitors soil moisture, waters the plant with the M5Stack Watering Unit, and controls the office AC over IR.
- **Host/**: Windows 11 tray app (Tauri 2 + Rust). It shows status, controls the AC and watering, and views the log over Bluetooth LE.
- **System/**: shared context for both parts: requirements, decisions, roadmap and the BLE protocol.

Start with [System/OVERVIEW.md](System/OVERVIEW.md), then [System/ROADMAP.md](System/ROADMAP.md).
Build instructions are in [FW/README.md](FW/README.md) and [Host/README.md](Host/README.md).

## License

[MIT](LICENSE)
