# Canopy Host: Architecture Decisions

Host-specific ADRs. System-wide decisions are in [System/DECISIONS.md](../System/DECISIONS.md). Use the template there.

---

## ADR-001: Toolchain and dependency versions

**Date**: 2026-12-19
**Status**: Accepted

**Context**: System ADR-002 chose Tauri 2 + Rust with `btleplug`. Builds must be reproducible on the Linux dev machine and on Windows.

**Decision**:

| Item | Version | Pinned by |
|------|---------|-----------|
| Rust | **1.100.1** (stable, 2026-11-25), edition 2024 | `Host/rust-toolchain.toml` |
| `tauri` / `tauri-build` | **2.13.1** / 2.8.1 | `Host/Cargo.toml` + `Cargo.lock` |
| `tauri-cli` | **2.13.1** (same minor as `tauri`) | `cargo install tauri-cli --version 2.13.1 --locked`, when first needed |
| `btleplug` | **0.13.6** | `Host/Cargo.toml` + `Cargo.lock` |
| Plugins (Phase 7) | notification 2.8.1, autostart 2.7.0, single-instance 2.5.5 | added when used |

`Cargo.lock` is committed. Versions change only deliberately, updating this table.

**Reasoning**: The latest stable releases on 2026-12-19. Tauri 2.13 needs Rust ≥1.92, so 1.100.1 covers it. `btleplug` 0.13.x is the maintained line (0.13.6 released 2026-12-14). An exact toolchain plus a committed lock file give identical builds on both machines.

**Alternatives considered**:
- **Floating `stable` toolchain**: rejected. A Rust update could change builds without a commit.
- **`btleplug` from git `master`**: rejected. Not reproducible; only if a needed fix (for example Windows pairing, Host 5.3) is unreleased.

**Consequences**: The frontend is plain static HTML in `Host/ui/` with no npm build for now. Whether to use a JS framework is decided in the Phase 7 brainstorm.

---

## ADR-002: Windows builds on GitHub Actions

**Date**: 2026-12-19
**Status**: Accepted

**Context**: Development happens on Linux, but `Canopy.exe` and `canopy-cli.exe` run on Windows 11. Tauri cannot be cross-compiled reliably.

**Decision**: The workflow `.github/workflows/host-windows.yml` builds both on a GitHub-hosted `windows-2025` runner. It runs the tests (except the app crate), builds release binaries with `--features canopy-app/custom-protocol`, and uploads them as a run artifact kept for 30 days. Triggers: pull requests and pushes to `main` that touch `Host/` (Markdown files excluded), tags `host-v*`, and manual runs. Third-party actions are pinned to commit SHAs.

**Reasoning**: Nothing to install on the Windows PC. Every exe comes from a known commit, built with the pinned toolchain (Host ADR-001). A PR shows whether the Windows build still works before merging.

**Alternatives considered**:
- **Build on the Windows PC** (Rust + Visual Studio Build Tools): not chosen. A full toolchain on that machine, and builds not tied to commits. It stays the fallback if Actions is unavailable.
- **Cross-compile from Linux (`cargo-xwin`)**: rejected. Experimental for Tauri, and it needs Microsoft SDK files under their licence.

**Consequences**:
- Builds use the private repo's free Actions minutes (2,000 a month on GitHub Free; Windows runners reportedly count double). Builds run only when `Host/` changes, not on every push.
- GitHub Free accounts without a payment method have sometimes reported "Usage blocked". If that happens: make the repo public or fall back to building on the Windows PC.
- Plain `cargo build` gives a dev build of the app. Release builds need `--features canopy-app/custom-protocol` (or the Tauri CLI).
- Tray behaviour still has to be checked by hand on Windows (CLAUDE.md).

---

## ADR-003: Our own pairing code beside btleplug

**Date**: 2026-12-28
**Status**: Accepted (Host task 5.3; tested on Windows 11)

**Context**: `btleplug` 0.13.6 scans, connects, reads and writes, but has no pairing on any system.

**Decision**: `canopy-ble/src/pairing.rs` pairs through BlueZ (`bluez-async`) on Linux and WinRT custom pairing (`windows`) on Windows. Both crates are the versions `btleplug` already uses. `btleplug` does everything else, except the search on Linux, which asks BlueZ for an LE-only scan: `btleplug`'s takes turns with a Classic Bluetooth scan, and finding the C6 took 10-17 s at times. Opening a connection is tried up to 3 times, as it sometimes fails just after a scan.

**Alternatives considered**:
- **Pair in the system's Bluetooth settings**: rejected as the only way. The app could not guide the user through it. It stays possible.
- **WinRT directly for everything**: rejected for now. It would not run on Linux, where development happens.

**Consequences**: The Windows code compiles from Linux (`cargo check --target x86_64-pc-windows-msvc`) but runs only on Windows. When the C6 refuses to pair, Windows reports only status 19 (failed), so the Host can't tell a closed window from another failure and asks the user to check the blue LED.
