/* PC tests for the IR frame logic (components/ir/ir_codec.c). */
#include "ir_codec.h"
#include "unity.h"

void setUp(void) {}
void tearDown(void) {}

/* Decode a raw NEC frame back to its 32 bits (LSB first), as a receiver would. */
static uint32_t nec_bits(const uint32_t *raw)
{
    uint32_t v = 0;
    for (int i = 0; i < 32; i++) {
        if (raw[2 + 2 * i + 1] == IR_NEC_ONE_SPACE_US) {
            v |= 1u << i;
        }
    }
    return v;
}

static void test_nec_layout(void)
{
    uint32_t raw[IR_NEC_RAW_LEN];
    TEST_ASSERT_EQUAL(IR_NEC_RAW_LEN, ir_nec_encode(0x10, 0x5A, raw));
    TEST_ASSERT_EQUAL_UINT32(IR_NEC_HDR_MARK_US, raw[0]);
    TEST_ASSERT_EQUAL_UINT32(IR_NEC_HDR_SPACE_US, raw[1]);
    for (int k = 2; k < IR_NEC_RAW_LEN; k += 2) {
        TEST_ASSERT_EQUAL_UINT32(IR_NEC_BIT_MARK_US, raw[k]); /* every bit and the end mark */
    }
    for (int k = 3; k < IR_NEC_RAW_LEN - 1; k += 2) {
        TEST_ASSERT_TRUE(raw[k] == IR_NEC_ZERO_SPACE_US || raw[k] == IR_NEC_ONE_SPACE_US);
    }
}

static void test_nec_bytes_lsb_first_with_inverses(void)
{
    uint32_t raw[IR_NEC_RAW_LEN];
    ir_nec_encode(0x10, 0x5A, raw);
    /* bytes on air: 0x10, 0xEF, 0x5A, 0xA5 */
    TEST_ASSERT_EQUAL_HEX32(0xA55AEF10u, nec_bits(raw));
    /* first bit sent is bit 0 of the address */
    ir_nec_encode(0x01, 0x00, raw);
    TEST_ASSERT_EQUAL_UINT32(IR_NEC_ONE_SPACE_US, raw[3]);
    TEST_ASSERT_EQUAL_UINT32(IR_NEC_ZERO_SPACE_US, raw[5]);
}

static void test_symbols_pair_marks_and_spaces(void)
{
    const uint32_t raw[] = {9000, 4500, 562, 1687};
    ir_symbol_t s[4];
    TEST_ASSERT_EQUAL(2, ir_raw_to_symbols(raw, 4, s, 4));
    TEST_ASSERT_EQUAL(9000, s[0].d0); TEST_ASSERT_EQUAL(1, s[0].l0);
    TEST_ASSERT_EQUAL(4500, s[0].d1); TEST_ASSERT_EQUAL(0, s[0].l1);
    TEST_ASSERT_EQUAL(562, s[1].d0);  TEST_ASSERT_EQUAL(1, s[1].l0);
    TEST_ASSERT_EQUAL(1687, s[1].d1); TEST_ASSERT_EQUAL(0, s[1].l1);
}

static void test_symbols_odd_count_padded_with_short_space(void)
{
    const uint32_t raw[] = {9000, 4500, 562};
    ir_symbol_t s[2];
    TEST_ASSERT_EQUAL(2, ir_raw_to_symbols(raw, 3, s, 2));
    TEST_ASSERT_EQUAL(562, s[1].d0); TEST_ASSERT_EQUAL(1, s[1].l0);
    TEST_ASSERT_EQUAL(1, s[1].d1);   TEST_ASSERT_EQUAL(0, s[1].l1);
}

static void test_symbols_split_long_mark(void)
{
    const uint32_t raw[] = {100000}; /* ir burst 100 */
    ir_symbol_t s[2];
    TEST_ASSERT_EQUAL(2, ir_raw_to_symbols(raw, 1, s, 2));
    TEST_ASSERT_EQUAL(IR_SYMBOL_MAX_US, s[0].d0); TEST_ASSERT_EQUAL(1, s[0].l0);
    TEST_ASSERT_EQUAL(IR_SYMBOL_MAX_US, s[0].d1); TEST_ASSERT_EQUAL(1, s[0].l1);
    TEST_ASSERT_EQUAL(IR_SYMBOL_MAX_US, s[1].d0); TEST_ASSERT_EQUAL(1, s[1].l0);
    TEST_ASSERT_EQUAL(100000 - 3 * IR_SYMBOL_MAX_US, s[1].d1);
    TEST_ASSERT_EQUAL(1, s[1].l1);
}

static void test_symbols_split_keeps_total_time(void)
{
    const uint32_t raw[] = {40000, 70000, 32767, 32768};
    ir_symbol_t s[8];
    size_t n = ir_raw_to_symbols(raw, 4, s, 8);
    TEST_ASSERT_NOT_EQUAL(0, n);
    uint32_t mark = 0, space = 0;
    for (size_t i = 0; i < n; i++) {
        TEST_ASSERT_NOT_EQUAL(0, s[i].d0);
        TEST_ASSERT_NOT_EQUAL(0, s[i].d1);
        *(s[i].l0 ? &mark : &space) += s[i].d0;
        *(s[i].l1 ? &mark : &space) += s[i].d1;
    }
    TEST_ASSERT_EQUAL_UINT32(40000 + 32767, mark);
    TEST_ASSERT_EQUAL_UINT32(70000 + 32768, space);
}

static void test_symbols_rejects_bad_input(void)
{
    ir_symbol_t s[4];
    const uint32_t zero[] = {562, 0, 562};
    TEST_ASSERT_EQUAL(0, ir_raw_to_symbols(zero, 3, s, 4));
    const uint32_t one[] = {562};
    TEST_ASSERT_EQUAL(0, ir_raw_to_symbols(one, 0, s, 4));
}

static void test_symbols_capacity(void)
{
    uint32_t raw[IR_NEC_RAW_LEN];
    ir_nec_encode(0x10, 0x5A, raw);
    ir_symbol_t s[34];
    TEST_ASSERT_EQUAL(34, ir_raw_to_symbols(raw, IR_NEC_RAW_LEN, s, 34)); /* exact fit */
    TEST_ASSERT_EQUAL(0, ir_raw_to_symbols(raw, IR_NEC_RAW_LEN, s, 33));
    const uint32_t two[] = {562, 562};
    TEST_ASSERT_EQUAL(1, ir_raw_to_symbols(two, 2, s, 1)); /* even count: no padding needed */
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_nec_layout);
    RUN_TEST(test_nec_bytes_lsb_first_with_inverses);
    RUN_TEST(test_symbols_pair_marks_and_spaces);
    RUN_TEST(test_symbols_odd_count_padded_with_short_space);
    RUN_TEST(test_symbols_split_long_mark);
    RUN_TEST(test_symbols_split_keeps_total_time);
    RUN_TEST(test_symbols_rejects_bad_input);
    RUN_TEST(test_symbols_capacity);
    return UNITY_END();
}
