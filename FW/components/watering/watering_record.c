/* The flash log record for each log entry of the watering logic (see watering_record.h). */
#include "watering_record.h"

flashlog_by_t watering_by_record(watering_by_t by)
{
    switch (by) {
    case WATERING_BY_C6:      return FLASHLOG_BY_C6;
    case WATERING_BY_BUTTON:  return FLASHLOG_BY_BUTTON;
    case WATERING_BY_HOST:    return FLASHLOG_BY_HOST;
    case WATERING_BY_CONSOLE: return FLASHLOG_BY_CONSOLE;
    case WATERING_BY_OTHER:   break;
    }
    return FLASHLOG_BY_OTHER;
}

static watering_record_t reading(flashlog_status_t st, uint32_t sample)
{
    return (watering_record_t){.type = FLASHLOG_SAMPLE, .flags = flashlog_status_flags(st), .data = sample};
}

static watering_record_t event(flashlog_type_t type, uint32_t data)
{
    return (watering_record_t){.type = (uint8_t)type, .data = data};
}

watering_record_t watering_log_record(const watering_log_t *e, uint32_t sample)
{
    uint32_t by = watering_by_record(e->by);
    switch (e->type) {
    case WATERING_LOG_SAMPLE_NOT_NEEDED: return reading(FLASHLOG_ST_NOT_NEEDED, sample);
    case WATERING_LOG_SAMPLE_BLOCKED:    return reading(FLASHLOG_ST_NOT_READY, sample);
    case WATERING_LOG_SAMPLE_LIMITED:    return reading(FLASHLOG_ST_LIMITED, sample);
    case WATERING_LOG_SAMPLE_TRIGGERED:  return reading(FLASHLOG_ST_TRIGGERED, sample);
    case WATERING_LOG_CHECK_OK:          return reading(FLASHLOG_ST_WATERING_OK, sample);
    case WATERING_LOG_CHECK_FAILED:      return reading(FLASHLOG_ST_FAILED, sample);
    case WATERING_LOG_AUTO_DONE:         return event(FLASHLOG_AUTO_DONE, 0);
    case WATERING_LOG_AUTO_STOPPED:      return event(FLASHLOG_AUTO_STOPPED, by);
    case WATERING_LOG_WARNING_RAISED:    return event(FLASHLOG_WARNING_RAISED, 0);
    case WATERING_LOG_WARNING_CLEARED:   return event(FLASHLOG_WARNING_CLEARED, 0);
    case WATERING_LOG_FAULT_ACK:         return event(FLASHLOG_FAULT_ACK, by);
    case WATERING_LOG_MANUAL_START:      return event(FLASHLOG_MANUAL_START, by);
    case WATERING_LOG_MANUAL_STOP:       return event(FLASHLOG_MANUAL_STOP, by);
    case WATERING_LOG_GUARD_STOP:        return event(FLASHLOG_GUARD_STOP, 0);
    case WATERING_LOG_PUMP_FAILED:       return event(FLASHLOG_PUMP_FAILED, 0);
    case WATERING_LOG_STATE_LOST:        return event(FLASHLOG_STATE_LOST, 0);
    }
    return (watering_record_t){0}; /* unreachable (-Wswitch): type 0 is never written */
}
