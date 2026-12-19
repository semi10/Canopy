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
