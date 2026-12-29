/* The Status message (see ble_status.h). Pure logic. */
#include "ble_status.h"

#include <string.h>

static void put16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static void put32(uint8_t *p, uint32_t v)
{
    put16(p, (uint16_t)v);
    put16(p + 2, (uint16_t)(v >> 16));
}

void ble_status_encode(const ble_status_t *s, uint8_t out[BLE_STATUS_LEN])
{
    memset(out, 0, BLE_STATUS_LEN);
    out[0] = BLE_PROTO_VERSION;
    out[1] = s->pct;
    put16(out + 2, s->mv);
    put16(out + 4, s->age_s);
    put16(out + 6, s->flags);
    put16(out + 8, s->blockers);
    out[10] = s->pump;
    out[11] = s->runs_24h;
    put16(out + 12, s->pump_elapsed_ds);
    put16(out + 14, s->pump_planned_ds);
    put16(out + 16, s->next_hourly_s);
    put16(out + 18, s->check_s);
    out[20] = s->cal_count;
    out[21] = s->cal_wet;
    out[22] = s->cal_code;
    put16(out + 24, s->cal_mv);
    put16(out + 26, s->cal_spread_mv);
    put32(out + 28, s->clock_s);
    put32(out + 32, s->uptime_s);
    put32(out + 36, s->log_oldest);
    put32(out + 40, s->log_newest);
}

bool ble_status_same(const ble_status_t *a, const ble_status_t *b)
{
    return a->pct == b->pct && a->mv == b->mv && a->reading_ms == b->reading_ms &&
           a->flags == b->flags && a->blockers == b->blockers && a->pump == b->pump &&
           a->runs_24h == b->runs_24h && a->pump_planned_ds == b->pump_planned_ds &&
           (a->check_s == BLE_NONE_U16) == (b->check_s == BLE_NONE_U16) &&
           a->cal_count == b->cal_count && (a->clock_s == 0) == (b->clock_s == 0) &&
           a->log_oldest == b->log_oldest && a->log_newest == b->log_newest;
}

uint16_t ble_u16_sat(int64_t v)
{
    return v < 0 ? 0 : v >= BLE_NONE_U16 ? BLE_NONE_U16 - 1 : (uint16_t)v;
}
