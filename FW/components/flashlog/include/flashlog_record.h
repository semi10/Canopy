/*
 * The log record (System ADR-012, PROTOCOL.md "Log record"; FW ADR-010).
 * Pure logic, no ESP-IDF headers (FW ADR-005), so it is unit-tested on the PC.
 *
 * 16 bytes, little-endian, the same in flash and over BLE:
 *   0 seq (u32)  4 time (u32)  8 data (u32)  12 type (u8)  13 flags (u8)  14 crc (u16)
 * The CRC is CRC-16/CCITT-FALSE (polynomial 0x1021, initial value 0xFFFF) over bytes 0-13.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define FLASHLOG_REC_SIZE 16

/* Record types. The numbers are part of the BLE contract: never renumber. */
typedef enum {
    FLASHLOG_SAMPLE = 1,          /* an hourly or check reading: data = mV and % (flashlog_sample_data), status in flags */
    FLASHLOG_BOOT = 2,            /* data = reset reason (FLASHLOG_RESET_*) */
    FLASHLOG_TIME_SET = 3,        /* the clock went from unset to set: time = the clock, data = uptime s */
    FLASHLOG_TIME_JUMP = 4,       /* a set moved the clock more than 2 s: data = correction s (int32) */
    FLASHLOG_SETTING = 5,         /* data = setting id (byte 0), new value (bytes 2-3) */
    FLASHLOG_CALIBRATION = 6,     /* data = 0 dry / 1 wet (byte 0), point mV (bytes 2-3, 0 = cleared) */
    FLASHLOG_MANUAL_START = 7,    /* data = who (FLASHLOG_BY_*) */
    FLASHLOG_MANUAL_STOP = 8,     /* data = who (FLASHLOG_BY_C6: it ran its time) */
    FLASHLOG_AUTO_DONE = 9,       /* an automatic run ran its time: the soak starts */
    FLASHLOG_AUTO_STOPPED = 10,   /* an automatic run stopped early: data = who */
    FLASHLOG_WARNING_RAISED = 11, /* the daily-limit warning */
    FLASHLOG_WARNING_CLEARED = 12,
    FLASHLOG_FAULT_ACK = 13,      /* data = who */
    FLASHLOG_GUARD_STOP = 14,     /* the pump's guard stopped a run late */
    FLASHLOG_PUMP_FAILED = 15,    /* the pump refused to start */
    FLASHLOG_STATE_LOST = 16,     /* the watering state was lost: fault raised */
    FLASHLOG_SETTINGS_RESET = 17, /* at boot, the settings were found lost: data = 1 NVS erased, 0 missing */
    FLASHLOG_LOG_ERASED = 64,     /* `log erase` (console, tests only); seq goes on */
    FLASHLOG_TEST = 65,           /* `log fill` (console, tests only): data = index */
    FLASHLOG_SECTOR_HEADER = 0xA5, /* internal to the ring, never read out */
} flashlog_type_t;

/* Flags: bit 0 unsynced; bits 1-3 the status of a sample. */
#define FLASHLOG_FLAG_UNSYNCED 0x01u
#define FLASHLOG_STATUS_SHIFT 1
#define FLASHLOG_STATUS_MASK 0x0Eu

/* Sample status (bits 1-3 of flags). Part of the BLE contract. */
typedef enum {
    FLASHLOG_ST_NONE = 0,
    FLASHLOG_ST_NOT_NEEDED = 1,  /* hourly: above critical */
    FLASHLOG_ST_TRIGGERED = 2,   /* hourly: at or below critical, automatic watering starts */
    FLASHLOG_ST_NOT_READY = 3,   /* hourly: automatic watering not ready (off, no amount, ...) */
    FLASHLOG_ST_LIMITED = 4,     /* hourly: dry, but the daily limit is reached */
    FLASHLOG_ST_WATERING_OK = 5, /* check: above critical */
    FLASHLOG_ST_FAILED = 6,      /* check: still dry or no valid %, fault raised */
} flashlog_status_t;

/* Who acted (data of MANUAL_*, AUTO_STOPPED, FAULT_ACK). Part of the BLE contract. */
typedef enum {
    FLASHLOG_BY_C6 = 0,
    FLASHLOG_BY_BUTTON = 1,
    FLASHLOG_BY_HOST = 2,
    FLASHLOG_BY_CONSOLE = 3,
    FLASHLOG_BY_OTHER = 4,
} flashlog_by_t;

/* Reset reason (data of BOOT). Part of the BLE contract. */
typedef enum {
    FLASHLOG_RESET_OTHER = 0,
    FLASHLOG_RESET_POWER_ON = 1,
    FLASHLOG_RESET_SOFTWARE = 2, /* restart (esp_restart) */
    FLASHLOG_RESET_PANIC = 3,
    FLASHLOG_RESET_WATCHDOG = 4,
    FLASHLOG_RESET_BROWNOUT = 5,
    FLASHLOG_RESET_EXTERNAL = 6, /* the reset pin, or a reset over USB (the console port opened, a flash) */
} flashlog_reset_t;

typedef struct {
    uint32_t seq;
    uint32_t time;
    uint32_t data;
    uint8_t type;
    uint8_t flags;
} flashlog_rec_t;

uint16_t flashlog_crc16(const uint8_t *p, int n);

/* Encode a record, with its CRC. */
void flashlog_rec_encode(const flashlog_rec_t *r, uint8_t out[FLASHLOG_REC_SIZE]);

/* Decode a record; false if the slot is blank or the CRC is wrong. */
bool flashlog_rec_decode(const uint8_t in[FLASHLOG_REC_SIZE], flashlog_rec_t *r);

/* True if all 16 bytes are 0xFF (an erased, never written slot). */
bool flashlog_slot_blank(const uint8_t in[FLASHLOG_REC_SIZE]);

static inline flashlog_status_t flashlog_status(const flashlog_rec_t *r)
{
    return (flashlog_status_t)((r->flags & FLASHLOG_STATUS_MASK) >> FLASHLOG_STATUS_SHIFT);
}

static inline uint8_t flashlog_status_flags(flashlog_status_t st)
{
    return (uint8_t)(((unsigned)st << FLASHLOG_STATUS_SHIFT) & FLASHLOG_STATUS_MASK);
}

/* A sample's data (System ADR-013): the raw mV (0: the read failed) in bytes 0-1, the % in
 * byte 2, and in byte 3 whether that % is valid. pct < 0: none. */
static inline uint32_t flashlog_sample_data(uint16_t mv, int pct)
{
    return mv | (pct < 0 ? 0 : (uint32_t)pct << 16 | 1u << 24);
}

static inline uint16_t flashlog_sample_mv(uint32_t data)
{
    return (uint16_t)data;
}

static inline int flashlog_sample_pct(uint32_t data)
{
    return data >> 24 & 1 ? (int)(data >> 16 & 0xFF) : -1;
}

/* Names for the console. */
const char *flashlog_type_name(uint8_t type);
const char *flashlog_status_name(flashlog_status_t st);
const char *flashlog_by_name(uint32_t by);
const char *flashlog_reset_name(uint32_t reason);
