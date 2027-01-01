# Canopy BLE Protocol

**Status**: Version 1, 2026-12-28 (FW task 5.1). Any change updates FW, Host and this file in the same PR. The decisions behind it are in [ADR-004, 005, 010 to 013](DECISIONS.md).

## Principles
- The C6 is the GATT peripheral; the Host and the future phone app are centrals ("clients"). Up to 2 connections at once.
- All values are little-endian with fixed layouts. **u8, u16, u32** are unsigned. Reserved bytes and bits are sent as 0 and ignored on receipt.
- **Versions:** byte 0 of every message is the layout version, now **1**. New fields are only added at the end, or in reserved space, without changing the version, so a client must accept a longer message and ignore the rest. Anything else raises the version. A client that meets a version it doesn't know stops and asks for an update.
- **Durations** end at 65534; 65535 means "none".

## Advertising
- Legacy (BLE 4.x), connectable, general discoverable: flags, the complete local name **`Canopy`** (FW `CANOPY_BLE_DEVICE_NAME`, Host `canopy_proto::DEVICE_NAME`) and the 128-bit service UUID. That is 29 of the 31 bytes.
- The C6 advertises while fewer than 2 devices are connected, inside and outside the pairing window.
- Anything can advertise this name and UUID. A client uses them only to find a C6 to pair with; after that it recognises its C6 by the bond.

## Security
- LE Secure Connections with bonding, no passkey ("Just Works").
- Every read, write and subscription needs an encrypted link with a stored bond.
- **Outside the pairing window** pairing is refused, and a connection not encrypted within 5 s is dropped.
- **During the pairing window** (opened by a triple press) a device may pair. The window closes as soon as one device has paired, or after 1 minute; a device that is already bonded and only reconnects doesn't close it. A device still not encrypted with a stored bond when the window closes is dropped. A device that lost its side of the bond can pair again here, which replaces its old bond.
- Up to 4 bonds. A fifth device replaces the one that connected least recently, never one that is connected.
- A client whose bond the C6 no longer holds (replaced, or cleared) fails to encrypt every time. It must forget its own side before it can pair again.

## Service

| | UUID | Access | Purpose |
|---|------|--------|---------|
| Service | `d3820001-79f4-4e49-aca7-f674ed03fcdc` | | |
| Status | `d3820002-79f4-4e49-aca7-f674ed03fcdc` | Read, Notify | What the C6 is doing now |
| Settings | `d3820003-79f4-4e49-aca7-f674ed03fcdc` | Read, Notify | The settings in force |
| Command | `d3820004-79f4-4e49-aca7-f674ed03fcdc` | Write with response, Notify | Commands and settings changes; their results |
| Log | `d3820005-79f4-4e49-aca7-f674ed03fcdc` | Write with response, Notify | Log requests; the records |

An empty service, `d38200ff-79f4-4e49-aca7-f674ed03fcdc`, closes the list. Clients ignore it; it makes a new characteristic visible to clients that remember the old list (FW ADR-012).

**After a firmware update** a bonded client may still know the old characteristics. The C6 tells it once to look again (*Service Changed*), which takes the client's system a few seconds: if a characteristic is missing, stay connected and look again for some seconds before giving up.

**MTU:** the C6 asks for 256. Status needs an ATT MTU of at least 64 to fit a notification. A client left with less gets it cut short, and reads the characteristic instead. The other messages work at the minimum MTU of 23.

**On connect** a client: encrypts, subscribes to all four, sets the time, reads Settings, then fetches the new log records. The C6 sends Status and Settings as soon as a client subscribes to them, so a fault raised while nobody was connected arrives at once. A client should still read both once after subscribing: when two programs on one computer share the connection, the C6 sees no new subscription for the second. Subscriptions last for one connection: the C6 forgets them when it ends, also for a bonded client.

## Status (48 bytes)

| Offset | Type | Field |
|--------|------|-------|
| 0 | u8 | version |
| 1 | u8 | moisture in %, 0-100; 255 = no valid % (flags bits 0-2 say why) |
| 2 | u16 | the same reading in raw mV; 0 = none |
| 4 | u16 | age of that reading in s; 65535 = no reading since boot |
| 6 | u16 | flags (below) |
| 8 | u16 | why automatic watering is not ready (below); 0 = ready |
| 10 | u8 | pump: 0 off, 1 automatic run, 2 manual run, 3 other (console, flow calibration) |
| 11 | u8 | automatic runs counted in the last 24 hours |
| 12 | u16 | pump: time run so far, in 0.1 s; 0 when off |
| 14 | u16 | pump: planned run time, in 0.1 s; 0 when off |
| 16 | u16 | s until the next hourly reading |
| 18 | u16 | s until the check after an automatic run; 65535 = none timed |
| 20 | u8 | calibrations finished since boot, counting 0-255 and round again; a change means a new result in the next fields |
| 21 | u8 | last calibration: 0 dry, 1 wet |
| 22 | u8 | last calibration: result code (see Codes); meaningless while the count is 0 and none has finished |
| 23 | u8 | reserved |
| 24 | u16 | last calibration: the point in mV; 0 = none |
| 26 | u16 | last calibration: spread of its readings in mV |
| 28 | u32 | the C6's clock, Unix seconds UTC; 0 = not set |
| 32 | u32 | uptime in s |
| 36 | u32 | oldest log record held; 0 = none |
| 40 | u32 | newest log record held; 0 = none |
| 44 | u32 | reserved |

**Flags:** bit 0 not calibrated; 1 sensor out of range (outside 100-3100 mV); 2 no reading, or it failed; 3 **fault**; 4 daily-limit warning; 5 settings reset; 6 log unavailable; 7 calibration running; 8 a check is due. Each is independent: bits 0 and 1 can both be set.

**Not ready** (automatic watering): bit 0 switched off; 1 no watering amount; 2 not calibrated; 3 sensor out of range; 4 fault; 5 daily limit reached; 6 busy (the pump runs, or a check is due).

**Notified** on subscribing, after every reading (at least once a minute while the pump is off), and whenever a field changes other than the running times, the clock and the uptime. While the pump runs a client counts its time itself.

## Settings (14 bytes)

| Offset | Type | Id | Field |
|--------|------|----|-------|
| 0 | u8 | | version |
| 1 | u8 | 0 | automatic watering: 0 off, 1 on |
| 2 | u8 | 1 | critical level, 5-95 % |
| 3 | u8 | 5 | waterings per day, 1-4 |
| 4 | u16 | 2 | watering amount, 1-500 ml; 0 = not set |
| 6 | u16 | 3 | flow rate, 10-500 in 0.1 ml/s |
| 8 | u16 | 4 | soak delay, 1-120 min |
| 10 | u16 | | dry point in mV; 0 = not set |
| 12 | u16 | | wet point in mV; 0 = not set |

The ids are used in commands, results and log records. Notified on subscribing and on every change, whoever made it. Settings change through the command *Change settings*; the calibration points only through *Calibrate*.

## Commands

A client writes a command and gets one result, as a notification on the same characteristic, to that client only. It must subscribe first: until then the write is refused with the ATT error 0xFD. A write shorter than 3 bytes is refused with 0x0D, as it has no number to answer.

**Command:** byte 0 version; byte 1 number, chosen by the client (counting up is enough); byte 2 operation; then the parameters.

| Op | Command | Parameters from byte 3 | Notes |
|----|---------|------------------------|-------|
| 1 | Set time | u32 Unix seconds UTC | Sent just after a whole second, since the time has no fraction |
| 2 | Acknowledge fault | | |
| 3 | Start manual watering | | Gives the set amount |
| 4 | Stop the pump | | Stops any run |
| 5 | Calibrate | u8: 0 dry, 1 wet | OK means started; about 10 s later the result is in Status |
| 6 | Change settings | u8 mask, u8 automatic, u8 critical, u8 per day, u16 amount, u16 flow, u16 soak (10 bytes) | Mask bit = setting id; the others are ignored. Checked together, and all changed or none. A bit without a setting is *malformed* |
| 7 | Clear *settings reset* | | Once the user has been told |
| 8 | Reformat the log | | Only while *log unavailable* is set. Takes up to a few seconds, and later commands wait for it. The log starts again from record 1 |
| 9 | Flow calibration run | | Runs the pump for **10 s**, whatever the amount. The client then asks for the ml measured and sets the flow rate to it: ml in 10 s = 0.1 ml/s. At the largest flow rate this gives 500 ml, the limit for a run |
| 10 | AC | u8 power, u8 mode, u8 temperature, u8 fan (4 bytes) | Sends the full state as one IR frame; the C6 keeps nothing (ADR-008). **Power:** 0 off, 1 leave it as it is, 2 switch it over (off to on, on to off). **Mode:** 1 cool, 2 heat, 3 auto, 4 dry, 5 fan. **Temperature:** 16-30 °C. **Fan:** 0 low, 1 medium, 2 high, 3 auto. Any other value is *malformed*. OK means the frame was sent: the AC gives no answer. Added in FW task 6.5; whether the AC obeys "off" is tested in FW task 6.3, and how clients use *power* is decided in 6.4 |

**Result (8 bytes):**

| Offset | Type | Field |
|--------|------|-------|
| 0 | u8 | version |
| 1 | u8 | the command's number |
| 2 | u8 | the command's operation |
| 3 | u8 | code |
| 4 | u8 | the setting id refused; 255 = none |
| 5 | u8 | reserved |
| 6 | u16 | the limit involved; 0 = none |

## Codes

The numbers never change. The C6 sends the code; the client words it.

| Code | Meaning | Limit |
|------|---------|-------|
| 0 | OK: done, or started | |
| 1 | Unknown operation | |
| 2 | Malformed: too short, or a parameter without meaning | |
| 3 | Unknown layout version | the C6's version |
| 4 | The pump is running | |
| 5 | The pump is not running | |
| 6 | No fault to acknowledge | |
| 7 | The watering amount is not set | |
| 8 | A setting is out of range (which one: setting id) | the nearest allowed value |
| 9 | Amount ÷ flow rate is longer than 75 s | the largest amount at that flow rate, ml |
| 10 | The time is before 2026-01-01 | |
| 11 | A calibration is already running | |
| 12 | Calibration: the readings spread too much | 20 mV |
| 13 | Calibration: the sensor reads outside 100-3100 mV | |
| 14 | Calibration: dry is not far enough above wet | 100 mV |
| 15 | Calibration: the sensor could not be read | |
| 16 | The log is available, so it is not reformatted | |
| 17 | The log is unavailable | |
| 18 | Reading or writing the flash failed | |
| 19 | Log transfer replaced by a newer request, or cancelled | |
| 20 | The pump did not start | |
| 21 | Busy: too many commands waiting, try again | |
| 22 | AC: the infrared frame could not be sent | |

A client that gets a code it doesn't know shows the number.

## Log transfer

**Request** (12 bytes, written to Log): u8 version; u8 number, chosen by the client; u8 operation (1 fetch, 2 cancel); u8 reserved; u32 *from*, the first sequence number wanted; u32 *count*, the most records to send, 0 = all. A cancel ignores *from* and *count*.

**Answers** (notified to that client only): any number of batches, then one end.

| Message | Layout |
|---------|--------|
| Batch | u8 version; u8 number; u8 kind = 0; u8 n; then n records of 16 bytes |
| End (12 bytes) | u8 version; u8 number; u8 kind = 1; u8 code; u32 records sent; u32 newest sequence number held when the fetch ended |

- Records come oldest first, with sequence numbers ≥ *from*. n is as many as fit: (MTU − 7) ÷ 16, so 15 at an MTU of 256 and 1 at the minimum of 23.
- Each client has one transfer at a time. A new request ends the running one with code 19. A cancel gets no answer of its own: the end (code 19) of the transfer it stops is the answer, and with nothing running nothing comes. A malformed request doesn't stop a running transfer.
- A gap in the sequence numbers means records lost on the C6, not in the transfer. The client checks each record's CRC and the count in the end message. After a broken connection it asks again from the last record it stored + 1.
- **Is it still the same log?** A client that has records asks first from the last one it stored (sequence number L), not L + 1. If the first record that comes back is L and all 16 bytes match, the log goes on. If L reads differently, or the C6's newest is below L, it is a new log, fetched from 1 and kept apart (ADR-012). If L is no longer held or no longer reads, the log goes on with a gap.

## Log record (fixed in FW task 4.1)

16 bytes, little-endian, the same in flash and over BLE ([ADR-012](DECISIONS.md)):

| Offset | Size | Field | Meaning |
|--------|------|-------|---------|
| 0 | 4 | seq | Sequence number, from 1, never reused; a gap means records lost (cut short by a power cut, or damaged in flash; FW ADR-010) |
| 4 | 4 | time | Unix seconds UTC; seconds since boot when *unsynced* is set |
| 8 | 4 | data | Depends on the type: raw mV and % (sample), setting and value, calibration point, who acted, reset reason (boot), uptime (time set), correction in seconds (time jump) |
| 12 | 1 | type | Sample or event kind |
| 13 | 1 | flags | Bit 0 *unsynced*; the sample status for samples |
| 14 | 2 | crc | CRC-16 over bytes 0-13 |

CRC-16/CCITT-FALSE: polynomial 0x1021, initial value 0xFFFF, no reflection, no final XOR (the check value of "123456789" is 0x29B1).

**Types** (the numbers never change; FW `flashlog_type_t`). Bytes 2-3 of *data* hold a u16 where a value is noted.

| Type | Name | data |
|------|------|------|
| 1 | Sample (hourly or check reading) | bytes 0-1 raw mV (0: the read failed); byte 2 the %; byte 3 bit 0 set when that % is valid (ADR-013, added in FW task 5.4: older samples have 0 there); the status in flags bits 1-3 |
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

A fault is raised by a sample with status 6, or by type 16. Setting ids are those of the Settings characteristic (FW `setting_id_t`). A record is written only when a stored value changes. Every boot starts with a boot record.

**Sample status** (flags bits 1-3): 1 no watering needed, 2 watering triggered, 3 automatic watering not ready, 4 daily limit reached, 5 watering OK (check), 6 watering failed, fault raised (check).

**Who**: 0 the C6, 1 button, 2 Host, 3 console, 4 other. **Reset reason**: 0 other, 1 power-on, 2 software, 3 panic, 4 watchdog, 5 brownout, 6 external (the reset pin, or a reset over USB: the console port opened, a flash).

Records made before the first time set of a boot are dated by the Host from that time set; a boot with none stays undated (ADR-012).
