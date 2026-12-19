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
