# Canopy BLE Protocol

**Status**: Draft outline. Version 1 is written in Phase 5. Any change updates FW, Host and this file in the same PR.

## Principles
- GATT peripheral on the C6; the Host and the future phone app are centrals.
- Nothing can be read, written or subscribed to until the link is encrypted with a stored bond; outside the pairing window a connection not encrypted within 5 s is dropped. New bonds only during the 1-minute pairing window (triple press). ADR-013.
- All values are little-endian with fixed layouts. Every characteristic payload starts with a 1-byte layout version.
- Moisture is sent as % (0-100, with a flag for no valid %) and as raw mV (ADR-013).
- Every command and settings change carries a number chosen by the client; the C6 answers that client with the number, OK or a reason code, and the limit involved if any (ADR-013).
- Up to 2 simultaneous connections. Notifications go to every subscribed client.

## Advertising
- Advertised name (complete local name): **`Canopy`**. FW `CANOPY_BLE_DEVICE_NAME`, Host `canopy_proto::DEVICE_NAME`.
- Legacy (BLE 4.x) advertising, general discoverable. Flags + name only; the service UUID is added in Phase 5.
- Phase 0: **non-connectable**. Phase 5 makes it connectable with bonding and the pairing window.
- Clients identify the C6 by name for now. Anything can advertise this name, so from Phase 5 clients **must** identify the C6 by its bond and the Canopy service UUID, not by name.

## Service sketch (to be finalised)

| Characteristic | Access | Purpose |
|----------------|--------|---------|
| Status | Read, Notify | Moisture %, fault flag, daily-limit warning flag (ADR-011), pump state (and whether the run is manual or automatic), time-synced flag, automatic watering state: off, on, or blocked and why (no watering amount, not calibrated, sensor out of range, fault, daily limit reached), the result of the last calibration, *settings reset* flag (ADR-010), *log unavailable* flag (ADR-012). No AC state: the C6 does not keep it (ADR-008) |
| Settings | Read, Write | Automatic watering on/off (default off), critical % (default 55), watering amount in ml, flow rate in ml/s (default 10), soak delay, waterings per day (ADR-007) |
| Command | Write | Set time (sent on a whole second, ADR-012), acknowledge fault, manual watering start/stop, calibrate dry/wet, reformat the log (refused unless *log unavailable* is raised; the log starts again from record 1, ADR-012), AC send (full state: power, mode, temperature, fan) |
| Log | Write (request), Notify (records) | Fetch records by sequence-number range, paged |

## Log record (fixed in FW task 4.1)

16 bytes, little-endian, the same in flash and over BLE ([ADR-012](DECISIONS.md)):

| Offset | Size | Field | Meaning |
|--------|------|-------|---------|
| 0 | 4 | seq | Sequence number, from 1, never reused; a gap means records lost (cut short by a power cut, or damaged in flash; FW ADR-010) |
| 4 | 4 | time | Unix seconds UTC; seconds since boot when *unsynced* is set |
| 8 | 4 | data | Depends on the type: raw mV (sample), setting and value, calibration point, who acted, reset reason (boot), uptime (time set), correction in seconds (time jump) |
| 12 | 1 | type | Sample or event kind |
| 13 | 1 | flags | Bit 0 *unsynced*; the sample status for samples |
| 14 | 2 | crc | CRC-16 over bytes 0-13 |

CRC-16/CCITT-FALSE: polynomial 0x1021, initial value 0xFFFF, no reflection, no final XOR (the check value of "123456789" is 0x29B1).

**Types** (the numbers never change; FW `flashlog_type_t`). Bytes 2-3 of *data* hold a u16 where a value is noted.

| Type | Name | data |
|------|------|------|
| 1 | Sample (hourly or check reading) | bytes 0-1 raw mV (0: the read failed); from FW task 5.4 byte 2 the %, byte 3 bit 0 set when that % is valid (ADR-013); the status in flags bits 1-3 |
| 2 | Boot | reset reason (below) |
| 3 | Time set (the clock went from unset to set) | seconds since boot at the set; *time* is the clock |
| 4 | Time jump (a set moved the clock more than 2 s) | correction in seconds, signed (i32) |
| 5 | Setting changed | byte 0 setting id, bytes 2-3 new value |
| 6 | Calibration changed | byte 0: 0 dry, 1 wet; bytes 2-3 point in mV (0 = cleared) |
| 7 | Manual watering start | who |
| 8 | Manual watering stop | who (C6: it ran its time) |
| 9 | Automatic watering done (ran its time, the soak starts) | 0 |
| 10 | Automatic watering stopped early | who |
| 11 | Daily-limit warning raised | 0 |
| 12 | Daily-limit warning cleared | 0 |
| 13 | Fault acknowledged | who |
| 14 | The pump's guard stopped a run late | 0 |
| 15 | The pump refused to start | 0 |
| 16 | Watering state lost, fault raised | 0 |
| 17 | Settings reset at boot: every setting back to its default, no calibration (added in FW task 4.4) | 1 NVS was erased, 0 the settings were missing (a new C6, or NVS lost them) |
| 64 | Log erased (console, tests only) | 0 |
| 65 | Test record (console `log fill`, tests only) | index |

A fault is raised by a sample with status 6, or by type 16. Setting ids are drafted in Phase 5 with the Settings characteristic; until then they are FW `setting_id_t` (0 automatic watering, 1 critical level, 2 amount, 3 flow rate, 4 soak delay, 5 waterings per day). A record is written only when a stored value changes. Every boot starts with a boot record.

**Sample status** (flags bits 1-3): 1 no watering needed, 2 watering triggered, 3 automatic watering not ready, 4 daily limit reached, 5 watering OK (check), 6 watering failed, fault raised (check).

**Who**: 0 the C6, 1 button, 2 Host, 3 console, 4 other. **Reset reason**: 0 other, 1 power-on, 2 software, 3 panic, 4 watchdog, 5 brownout, 6 external (the reset pin, or a reset over USB: the console port opened, a flash).

Records made before the first time set of a boot are dated by the Host from that time set; a boot with none stays undated (ADR-012).

## Open questions for Phase 5
- Byte layouts, UUIDs, reason codes and the log batch format (FW task 5.1; the rules are in ADR-013).
- AC command layout, which depends on the AC's protocol.
