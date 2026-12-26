/* IR frame building: pure logic (see ir_codec.h). */
#include "ir_codec.h"

#include <stdbool.h>

/* Write one half-symbol at position `half` (two halves per symbol). */
static bool put_half(ir_symbol_t *out, size_t cap, size_t half, uint8_t level, uint16_t us)
{
    size_t i = half / 2;
    if (i >= cap) {
        return false;
    }
    if (half % 2 == 0) {
        out[i].d0 = us;
        out[i].l0 = level;
    } else {
        out[i].d1 = us;
        out[i].l1 = level;
    }
    return true;
}

size_t ir_raw_to_symbols(const uint32_t *raw_us, size_t n, ir_symbol_t *out, size_t cap)
{
    if (n == 0) {
        return 0;
    }
    size_t half = 0;
    for (size_t k = 0; k < n; k++) {
        uint8_t level = (k % 2 == 0) ? 1 : 0; /* even entries are marks */
        uint32_t left = raw_us[k];
        if (left == 0) {
            return 0;
        }
        while (left > 0) {
            uint32_t part = left > IR_SYMBOL_MAX_US ? IR_SYMBOL_MAX_US : left;
            if (!put_half(out, cap, half++, level, (uint16_t)part)) {
                return 0;
            }
            left -= part;
        }
    }
    if (half % 2 == 1 && !put_half(out, cap, half++, 0, 1)) {
        return 0;
    }
    return half / 2;
}

size_t ir_nec_encode(uint8_t addr, uint8_t cmd, uint32_t out[IR_NEC_RAW_LEN])
{
    const uint8_t bytes[4] = {addr, (uint8_t)~addr, cmd, (uint8_t)~cmd};
    size_t k = 0;
    out[k++] = IR_NEC_HDR_MARK_US;
    out[k++] = IR_NEC_HDR_SPACE_US;
    for (int b = 0; b < 4; b++) {
        for (int bit = 0; bit < 8; bit++) {
            out[k++] = IR_NEC_BIT_MARK_US;
            out[k++] = ((bytes[b] >> bit) & 1u) ? IR_NEC_ONE_SPACE_US : IR_NEC_ZERO_SPACE_US;
        }
    }
    out[k++] = IR_NEC_BIT_MARK_US;
    return k;
}
