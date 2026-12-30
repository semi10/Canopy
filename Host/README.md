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
## Windows binaries
Built by GitHub Actions ([Host ADR-002](DECISIONS.md)) on pull requests and pushes to `main` that change `Host/` (not just its Markdown files), on `host-v*` tags, and on demand (Actions tab, **Host Windows build**, **Run workflow**). Open the run on GitHub and download **canopy-windows-<commit>** under *Artifacts*. It contains `Canopy.exe` and `canopy-cli.exe`, needs no installer, and runs on Windows 11 (WebView2 is built in).

To build a release locally: `cargo build --release -p canopy-app --features canopy-app/custom-protocol`. Without the feature you get a dev build.

## Build and run
```sh
cd Host
cargo build                       # whole workspace
cargo test                        # unit tests
cargo run -p canopy-cli -- --help
cargo run -p canopy-cli -- scan   # find the C6; exit code 1 if none heard (--all lists every device)
cargo run -p canopy-cli -- pair   # pair (press the C6's button three times first), then show Status
cargo run -p canopy-cli -- status # what the C6 is doing (--watch 60: every change for a minute)
cargo run -p canopy-cli -- settings
cargo run -p canopy-cli -- set --amount 200 --critical 50   # all of them or none
cargo run -p canopy-cli -- calibrate wet
cargo run -p canopy-cli -- diagnose # Windows only: what Windows finds on the C6, step by step
cargo run -p canopy-cli -- log    # fetch the new log records into canopy-log.bin and show the newest
cargo run -p canopy-cli -- follow # stay connected as the tray app does, coming back after a lost connection (300 s; `follow 60` for a minute)
# also: time, ack, water, stop, flow-run, clear-reset, reformat-log
# water and flow-run RUN THE PUMP

# check the Windows-only code from Linux (once: rustup target add x86_64-pc-windows-msvc)
cargo check -p canopy-cli --target x86_64-pc-windows-msvc
cargo run -p canopy-app           # tray app (Phase 0: an empty window)
```
In VS Code: Terminal > Run Task: *Host: build*, *Host: test*, *Host: canopy-cli scan* (`.vscode/tasks.json`).

## Layout
| Path | Contents |
|------|----------|
| `crates/canopy-proto/` | Protocol layouts from `System/PROTOCOL.md`. Pure Rust, no I/O, unit-tested |
| `crates/canopy-ble/` | BLE transport (btleplug): scan and connect; `session.rs` follows Status and Settings, sends commands and fetches the log; `link.rs` is the tray app's lasting connection, which reconnects by itself; `log_store.rs` keeps this computer's copy of the log; `pairing.rs` pairs through BlueZ or WinRT, which btleplug cannot |
| `crates/canopy-cli/` | `canopy-cli` test tool |
| `src-tauri/` | Tauri app (`canopy-app`, binary `Canopy`). `icons/` are placeholders until task 7.1 |
| `ui/` | Static frontend (plain HTML for now) |
| `rust-toolchain.toml` | Exact Rust version |
| `Cargo.lock` | Exact dependency versions, committed |
