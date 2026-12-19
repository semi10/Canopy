# Canopy FW: Architecture Decisions

FW-specific ADRs. System-wide decisions (framework, protocol, log design, safety rules) are in [System/DECISIONS.md](../System/DECISIONS.md). Use the template there.

---

## ADR-001: ESP-IDF version pinned to v6.1.1

**Date**: 2026-12-19
**Status**: Accepted

**Context**: System ADR-001 chose ESP-IDF. The firmware must build the same way on every machine and stay supported for the life of the device. On 2026-12-19 the release lines were: v6.1.1 (latest stable, 2026-11-16), v6.0.3, v5.5.7 (older maintained line), and v6.2-beta1 (pre-release).

**Decision**: Build with ESP-IDF **v6.1.1**, exact tag. The project manifest (`FW/main/idf_component.yml`) restricts the IDF version to `>=6.1.1,<6.2`, so building with any other line fails. Moving to a later v6.1.x bugfix release, or to v6.2+, is a deliberate change that updates this ADR and `FW/README.md`.

**Reasoning**:
- It is the newest stable release, and Espressif supports each minor line for 30 months from its first release (v6.1: 2026-08-27), so updates continue until about early 2029.
- Everything Canopy needs is in it on the C6: NimBLE, the RMT TX driver (IR and WS2812), oneshot ADC with calibration, NVS, custom partition tables, and the USB Serial/JTAG console.
- Starting on v6 avoids a v5 to v6 migration later (v6 removed the legacy drivers).

**Alternatives considered**:
- **v5.5.x**: rejected. It is older, closer to end of support, and would need migrating to v6 later.
- **v6.0.x**: rejected. Same major version, but a shorter support window than v6.1 and no benefit.
- **v6.2-beta1**: rejected. Not a stable release.
- **Floating "latest" or the `release/v6.1` branch**: rejected. Builds would not be reproducible.

**Consequences**: Managed components (for example `espressif/led_strip`) must support IDF 6.1. Some examples and forum answers online still target v5 APIs and need adapting.

---

## ADR-002: Build configuration: `sdkconfig.defaults` is the source, `dependencies.lock` is committed

**Date**: 2026-12-19
**Status**: Accepted

**Context**: ESP-IDF generates `sdkconfig` (about 2,000 lines) from `sdkconfig.defaults`, and the component manager writes `dependencies.lock` with the exact versions of downloaded components.

**Decision**: Only `FW/sdkconfig.defaults` is committed; `FW/sdkconfig` is generated and ignored. A setting changed in `menuconfig` must be copied into `sdkconfig.defaults` to count. `FW/dependencies.lock` **is** committed, so every build uses the same component versions (for example `espressif/led_strip` 3.1.1).

**Reasoning**: The defaults file shows only what Canopy deliberately changes, so diffs stay readable. The lock file makes builds reproducible, which is the same goal as pinning IDF in ADR-001.

**Alternatives considered**:
- **Commit `sdkconfig`**: rejected. Huge diffs that hide the few real choices, and it churns on every IDF update.
- **Ignore `dependencies.lock`** (the original `.gitignore`): rejected. Component versions could drift between machines.

---

## ADR-003: Flash partition layout with two app slots

**Date**: 2026-12-19
**Status**: Accepted

**Context**: 4 MB flash. The log needs its own 256 KB partition (System ADR-006). Changing the partition table later requires erasing the whole flash, which loses the log and the BLE bonds.

**Decision** (`FW/partitions.csv`):

| Partition | Type | Offset | Size |
|-----------|------|--------|------|
| `nvs` | data/nvs | 0x9000 | 80 KB |
| `otadata` | data/ota | 0x1D000 | 8 KB |
| `phy_init` | data/phy | 0x1F000 | 4 KB |
| `ota_0` | app | 0x20000 | 1.75 MB |
| `ota_1` | app | 0x1E0000 | 1.75 MB |
| `log` | data/0x40 | 0x3A0000 | 256 KB |
| `coredump` | data/coredump | 0x3E0000 | 64 KB |
| spare | | 0x3F0000 | 64 KB |

**Reasoning**:
- **Two app slots, though OTA updates are not planned**: firmware is updated over USB. The slots cost nothing (the app is about 0.25 MB now and expected under 1 MB), and they let OTA (for example over BLE from the Host) be added later without re-partitioning.
- **NVS 80 KB**: settings, calibration and bonds need far less. The space before the 64 KB-aligned first app slot would otherwise be lost, and a bigger NVS wears more slowly.
- **Core dump**: a crash in the office can be read back later over USB (`idf.py coredump-info`).
- **Log subtype 0x40**: the first custom data subtype; the firmware finds it by its label `log`.

**Alternatives considered**:
- **Single factory app slot**: rejected by Semion. It frees space nothing needs and makes OTA a re-partitioning job.
- **Default 24 KB NVS**: rejected. Same flash use, less wear headroom.

**Consequences**: The app must stay under 1.75 MB. `idf.py build` checks this.

