# Canopy BLE Protocol

**Status**: Draft outline. Version 1 is written in Phase 5. Any change updates FW, Host and this file in the same PR.

## Principles
- GATT peripheral on the C6; the Host and the future phone app are centrals.
- Only bonded devices may connect. New bonds only during the 1-minute pairing window (triple press).
- All values are little-endian with fixed layouts. Every characteristic payload starts with a 1-byte layout version.
- Moisture is always sent as % (0-100). Raw readings never go over BLE.
- Up to 2 simultaneous connections. Notifications go to every subscribed client.

## Advertising
- Advertised name (complete local name): **`Canopy`**. FW `CANOPY_BLE_DEVICE_NAME`, Host `canopy_proto::DEVICE_NAME`.
- Legacy (BLE 4.x) advertising, general discoverable. Flags + name only; the service UUID is added in Phase 5.
- Phase 0: **non-connectable**. Phase 5 makes it connectable with bonding and the pairing window.
- Clients identify the C6 by name for now. Anything can advertise this name, so from Phase 5 clients **must** identify the C6 by its bond and the Canopy service UUID, not by name.

## Service sketch (to be finalised)

| Characteristic | Access | Purpose |
|----------------|--------|---------|
| Status | Read, Notify | Moisture %, fault flag, daily-limit warning flag (ADR-011), pump state (and whether the run is manual or automatic), time-synced flag, automatic watering state: off, on, or blocked and why (no watering amount, not calibrated, sensor out of range, fault, daily limit reached), the result of the last calibration, *settings reset* flag (ADR-010). No AC state: the C6 does not keep it (ADR-008) |
| Settings | Read, Write | Automatic watering on/off (default off), critical % (default 55), watering amount in ml, flow rate in ml/s (default 10), soak delay, waterings per day (ADR-007) |
| Command | Write | Set time, acknowledge fault, manual watering start/stop, calibrate dry/wet, AC send (full state: power, mode, temperature, fan) |
| Log | Write (request), Notify (records) | Fetch records by sequence-number range, paged |

## Log record (draft, fixed in FW task 4.1)

16 bytes, little-endian, the same in flash and over BLE ([ADR-012](DECISIONS.md)):

| Offset | Size | Field | Meaning |
|--------|------|-------|---------|
| 0 | 4 | seq | Sequence number, from 1, never reused |
| 4 | 4 | time | Unix seconds UTC; seconds since boot when *unsynced* is set |
| 8 | 4 | data | Depends on the type: raw mV (sample), setting and value, calibration point, who acted, reset reason (boot), uptime (time set), correction in seconds (time jump) |
| 12 | 1 | type | Sample or event kind |
| 13 | 1 | flags | Bit 0 *unsynced*; the sample status for samples |
| 14 | 2 | crc | CRC-16 over bytes 0-13 |

Records made before the first time set of a boot are dated by the Host from that time set; a boot with none stays undated (ADR-012).

## Open questions for Phase 5
- MTU and paging size for log transfer.
- Command acknowledgement: write-with-response only, or a separate result notification.
- AC command layout, which depends on the AC's protocol.
