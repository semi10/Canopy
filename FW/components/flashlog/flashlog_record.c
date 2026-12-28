/* The log record (see flashlog_record.h). Pure logic. */
#include "flashlog_record.h"

uint16_t flashlog_crc16(const uint8_t *p, int n)
{
    uint16_t crc = 0xFFFF;
    for (int i = 0; i < n; i++) {
        crc ^= (uint16_t)(p[i] << 8);
        for (int b = 0; b < 8; b++) {
            crc = (crc & 0x8000) ? (uint16_t)((crc << 1) ^ 0x1021) : (uint16_t)(crc << 1);
        }
    }
    return crc;
}

static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static uint32_t get32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

void flashlog_rec_encode(const flashlog_rec_t *r, uint8_t out[FLASHLOG_REC_SIZE])
{
    put32(out, r->seq);
    put32(out + 4, r->time);
    put32(out + 8, r->data);
    out[12] = r->type;
    out[13] = r->flags;
    uint16_t crc = flashlog_crc16(out, 14);
    out[14] = (uint8_t)crc;
    out[15] = (uint8_t)(crc >> 8);
}

bool flashlog_slot_blank(const uint8_t in[FLASHLOG_REC_SIZE])
{
    for (int i = 0; i < FLASHLOG_REC_SIZE; i++) {
        if (in[i] != 0xFF) {
            return false;
        }
    }
    return true;
}

bool flashlog_rec_decode(const uint8_t in[FLASHLOG_REC_SIZE], flashlog_rec_t *r)
{
    if (flashlog_slot_blank(in)) {
        return false;
    }
    uint16_t crc = (uint16_t)(in[14] | in[15] << 8);
    if (crc != flashlog_crc16(in, 14)) {
        return false;
    }
    r->seq = get32(in);
    r->time = get32(in + 4);
    r->data = get32(in + 8);
    r->type = in[12];
    r->flags = in[13];
    return true;
}

const char *flashlog_type_name(uint8_t type)
{
    switch ((flashlog_type_t)type) {
    case FLASHLOG_SAMPLE: return "sample";
    case FLASHLOG_BOOT: return "boot";
    case FLASHLOG_TIME_SET: return "time set";
    case FLASHLOG_TIME_JUMP: return "time jump";
    case FLASHLOG_SETTING: return "setting";
    case FLASHLOG_CALIBRATION: return "calibration";
    case FLASHLOG_MANUAL_START: return "manual start";
    case FLASHLOG_MANUAL_STOP: return "manual stop";
    case FLASHLOG_AUTO_DONE: return "automatic done";
    case FLASHLOG_AUTO_STOPPED: return "automatic stopped early";
    case FLASHLOG_WARNING_RAISED: return "daily-limit warning raised";
    case FLASHLOG_WARNING_CLEARED: return "daily-limit warning cleared";
    case FLASHLOG_FAULT_ACK: return "fault acknowledged";
    case FLASHLOG_GUARD_STOP: return "guard stopped the pump";
    case FLASHLOG_PUMP_FAILED: return "pump refused to start";
    case FLASHLOG_STATE_LOST: return "watering state lost";
    case FLASHLOG_SETTINGS_RESET: return "settings reset";
    case FLASHLOG_LOG_ERASED: return "log erased";
    case FLASHLOG_TEST: return "test";
    case FLASHLOG_SECTOR_HEADER: return "sector header";
    }
    return "?";
}

const char *flashlog_status_name(flashlog_status_t st)
{
    switch (st) {
    case FLASHLOG_ST_NONE: return "-";
    case FLASHLOG_ST_NOT_NEEDED: return "no watering needed";
    case FLASHLOG_ST_TRIGGERED: return "watering triggered";
    case FLASHLOG_ST_NOT_READY: return "automatic watering not ready";
    case FLASHLOG_ST_LIMITED: return "daily limit reached";
    case FLASHLOG_ST_WATERING_OK: return "watering OK";
    case FLASHLOG_ST_FAILED: return "watering failed (fault)";
    }
    return "?";
}

const char *flashlog_by_name(uint32_t by)
{
    switch ((flashlog_by_t)by) {
    case FLASHLOG_BY_C6: return "C6";
    case FLASHLOG_BY_BUTTON: return "button";
    case FLASHLOG_BY_HOST: return "Host";
    case FLASHLOG_BY_CONSOLE: return "console";
    case FLASHLOG_BY_OTHER: return "other";
    }
    return "?";
}

const char *flashlog_reset_name(uint32_t reason)
{
    switch ((flashlog_reset_t)reason) {
    case FLASHLOG_RESET_OTHER: return "other";
    case FLASHLOG_RESET_POWER_ON: return "power-on";
    case FLASHLOG_RESET_SOFTWARE: return "software";
    case FLASHLOG_RESET_PANIC: return "panic";
    case FLASHLOG_RESET_WATCHDOG: return "watchdog";
    case FLASHLOG_RESET_BROWNOUT: return "brownout";
    case FLASHLOG_RESET_EXTERNAL: return "external";
    }
    return "?";
}
