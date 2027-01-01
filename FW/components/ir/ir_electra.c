/* Electra AC frames: pure logic (see ir_electra.h). */
#include "ir_electra.h"

#define FIXED_BITS ((1ull << 23) | (1ull << 1))

uint64_t ir_electra_code(const ir_electra_t *ac)
{
    bool mode_ok = (ac->mode >= IR_ELECTRA_COOL && ac->mode <= IR_ELECTRA_FAN) ||
                   ac->mode == IR_ELECTRA_OFF;
    if (!mode_ok || (unsigned)ac->fan > IR_ELECTRA_FAN_AUTO ||
        ac->temp_c < IR_ELECTRA_TEMP_MIN || ac->temp_c > IR_ELECTRA_TEMP_MAX) {
        return 0;
    }
    return FIXED_BITS | (uint64_t)ac->power_toggle << 33 | (uint64_t)ac->mode << 30 |
           (uint64_t)ac->fan << 28 | (uint64_t)ac->swing << 25 | (uint64_t)(ac->temp_c - 15) << 19;
}

/* Add units at a level; even entries are marks, and equal neighbours merge. */
static size_t add(uint32_t *out, size_t n, bool mark, uint32_t units)
{
    if (n > 0 && ((n - 1) % 2 == 0) == mark) {
        out[n - 1] += units * IR_ELECTRA_UNIT_US;
        return n;
    }
    out[n] = units * IR_ELECTRA_UNIT_US;
    return n + 1;
}

size_t ir_electra_encode(uint64_t code, uint32_t out[IR_ELECTRA_RAW_MAX])
{
    if (code >> IR_ELECTRA_BITS != 0) {
        return 0;
    }
    size_t n = 0;
    for (int r = 0; r < IR_ELECTRA_REPEATS; r++) {
        n = add(out, n, true, 3);
        n = add(out, n, false, 3);
        for (int b = IR_ELECTRA_BITS - 1; b >= 0; b--) {
            bool one = (code >> b) & 1u;
            n = add(out, n, !one, 1);
            n = add(out, n, one, 1);
        }
    }
    return add(out, n, true, 4);
}
