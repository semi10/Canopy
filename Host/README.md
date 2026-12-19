# Canopy Host

Windows 11 tray app (Tauri 2 + Rust) and the `canopy-cli` test tool. See [System/OVERVIEW.md](../System/OVERVIEW.md) for behaviour.

## Prerequisites (Linux dev machine, Ubuntu)
```sh
# Rust: rust-toolchain.toml selects the exact version (Host ADR-001)
curl --proto '=https' --tlsv1.2 -sSf https://sh.rustup.rs | sh -s -- -y
. "$HOME/.cargo/env"

# System libraries: D-Bus for btleplug, WebKitGTK and friends for Tauri
sudo apt-get install -y build-essential pkg-config libssl-dev libdbus-1-dev \
    libwebkit2gtk-4.1-dev libayatana-appindicator3-dev librsvg2-dev libxdo-dev
```
Windows build steps are decided in Host task 0.4.

## Build and run
```sh
cd Host
cargo build                       # whole workspace
cargo test                        # unit tests
cargo run -p canopy-cli -- --help
cargo run -p canopy-cli -- scan   # find the C6; exit code 1 if none heard (--all lists every device)
cargo run -p canopy-app           # tray app (Phase 0: an empty window)
```

## Layout
| Path | Contents |
|------|----------|
| `crates/canopy-proto/` | Protocol layouts from `System/PROTOCOL.md`. Pure Rust, no I/O, unit-tested |
| `crates/canopy-ble/` | BLE transport (btleplug): scan, connect, characteristics |
| `crates/canopy-cli/` | `canopy-cli` test tool |
| `src-tauri/` | Tauri app (`canopy-app`, binary `Canopy`). `icons/` are placeholders until task 7.1 |
| `ui/` | Static frontend (plain HTML for now) |
| `rust-toolchain.toml` | Exact Rust version |
| `Cargo.lock` | Exact dependency versions, committed |
