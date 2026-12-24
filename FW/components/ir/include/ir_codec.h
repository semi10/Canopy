/*
 * IR frame building: pure logic, no ESP-IDF headers (FW ADR-005), tested on the PC.
 *
 * A frame is a "raw" list of durations in microseconds that alternates
 * mark (IR carrier on) and space (carrier off), starting with a mark.
 * Every protocol encoder (the NEC test frame now, the AC protocol in Phase 6)
 * produces this list; ir_raw_to_symbols turns it into RMT symbols.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

/* RMT runs at 1 tick = 1 us; one half-symbol holds at most 15 bits of ticks. */
#define IR_SYMBOL_MAX_US 32767u

/* One RMT symbol: two halves, each a level (1 = mark) and a duration in us.
 * Mirrors the hardware's rmt_symbol_word_t without depending on it. */
typedef struct {
    uint16_t d0;
    uint8_t l0;
    uint16_t d1;
    uint8_t l1;
} ir_symbol_t;

/*
 * Convert a raw frame (n durations, mark first) into symbols.
 * Durations above IR_SYMBOL_MAX_US are split across several halves of the
 * same level. If the last symbol has only its first half filled, the second
 * half is a 1 us space (a zero duration would mean "end" to the hardware).
 * Returns the number of symbols written, or 0 if n is 0, any duration is 0,
 * or the result does not fit in cap.
 */
size_t ir_raw_to_symbols(const uint32_t *raw_us, size_t n, ir_symbol_t *out, size_t cap);

/* NEC test frame (task 1.9): 9 ms mark, 4.5 ms space, then address, ~address,
 * command, ~command, each LSB first, then a final mark. */
#define IR_NEC_RAW_LEN 67
#define IR_NEC_HDR_MARK_US 9000u
#define IR_NEC_HDR_SPACE_US 4500u
#define IR_NEC_BIT_MARK_US 562u
#define IR_NEC_ZERO_SPACE_US 562u
#define IR_NEC_ONE_SPACE_US 1687u

/* Fill out[IR_NEC_RAW_LEN] and return IR_NEC_RAW_LEN. */
size_t ir_nec_encode(uint8_t addr, uint8_t cmd, uint32_t out[IR_NEC_RAW_LEN]);
