/* PC tests for the Electra AC frames (components/ir/ir_electra.c), against what
 * the AC's replacement remote sent on 2026-12-29 (VS1838B and logic analyzer). */
#include "ir_electra.h"
#include "unity.h"

void setUp(void) {}
void tearDown(void) {}

#define ARRAY_LEN(a) (sizeof(a) / sizeof((a)[0]))

/* Every different code recorded, with the button pressed. */
static const struct {
    const char *press;
    ir_electra_t ac;
    uint64_t code;
} RECORDED[] = {
    {"power, off to on", {true, IR_ELECTRA_COOL, IR_ELECTRA_FAN_LOW, 24, true}, 0x242C80002},
    {"temperature up", {false, IR_ELECTRA_COOL, IR_ELECTRA_FAN_LOW, 25, true}, 0x042D00002},
    {"temperature down", {false, IR_ELECTRA_COOL, IR_ELECTRA_FAN_LOW, 24, true}, 0x042C80002},
    {"fan speed", {false, IR_ELECTRA_COOL, IR_ELECTRA_FAN_MED, 24, true}, 0x052C80002},
    {"heating, swing on", {false, IR_ELECTRA_HEAT, IR_ELECTRA_FAN_AUTO, 24, true}, 0x0B2C80002},
    {"power, on to off", {true, IR_ELECTRA_COOL, IR_ELECTRA_FAN_AUTO, 26, false}, 0x270D80002},
    {"power, off to on, fan auto", {true, IR_ELECTRA_COOL, IR_ELECTRA_FAN_AUTO, 24, false}, 0x270C80002},
    {"auto", {false, IR_ELECTRA_AUTO, IR_ELECTRA_FAN_AUTO, 23, false}, 0x0F0C00002},
    {"cool", {false, IR_ELECTRA_COOL, IR_ELECTRA_FAN_AUTO, 24, false}, 0x070C80002},
    {"heating", {false, IR_ELECTRA_HEAT, IR_ELECTRA_FAN_AUTO, 24, false}, 0x0B0C80002},
    {"dry", {false, IR_ELECTRA_DRY, IR_ELECTRA_FAN_LOW, 23, false}, 0x100C00002},
    {"fan mode", {false, IR_ELECTRA_FAN, IR_ELECTRA_FAN_AUTO, 24, false}, 0x170C80002},
    {"fan speed low", {false, IR_ELECTRA_COOL, IR_ELECTRA_FAN_LOW, 24, false}, 0x040C80002},
    {"fan speed medium", {false, IR_ELECTRA_COOL, IR_ELECTRA_FAN_MED, 24, false}, 0x050C80002},
    {"fan speed high", {false, IR_ELECTRA_COOL, IR_ELECTRA_FAN_HIGH, 24, false}, 0x060C80002},
    {"swing on", {false, IR_ELECTRA_COOL, IR_ELECTRA_FAN_AUTO, 24, true}, 0x072C80002},
};

/* The first press (code 0x242C80002) as the receiver saw it, in us, mark first. */
static const uint32_t RECORDED_US[] = {
    2846, 4138, 1810, 1130, 837, 2132, 1783, 1129, 838, 1123, 838, 1151, 809, 2104,
    1811, 2109, 839, 1125, 1809, 1130, 837, 2103, 1812, 1130, 837, 1123, 838, 1123,
    838, 1123, 838, 1122, 838, 1123, 838, 1122, 838, 1123, 838, 1124, 836, 1123,
    838, 1122, 839, 1122, 838, 1124, 837, 1124, 837, 1123, 837, 1152, 809, 2102,
    1841, 1101, 2876, 4107, 1839, 1101, 868, 2074, 1840, 1100, 867, 1094, 867, 1091,
    869, 2102, 1813, 2109, 839, 1093, 1842, 1100, 866, 2073, 1842, 1100, 891, 1098,
    839, 1094, 891, 1068, 868, 1094, 868, 1121, 863, 1068, 893, 1068, 893, 1067,
    893, 1069, 892, 1097, 864, 1067, 893, 1068, 893, 1068, 893, 1097, 863, 1069,
    892, 2076, 1839, 1075, 2900, 4081, 1866, 1074, 893, 2048, 1868, 1073, 894, 1095,
    864, 1096, 866, 2048, 1866, 2054, 893, 1066, 1869, 1072, 895, 2046, 1869, 1074,
    893, 1033, 927, 1066, 895, 1064, 895, 1036, 926, 1067, 894, 1067, 893, 1067,
    894, 1067, 894, 1066, 894, 1067, 894, 1068, 893, 1065, 895, 1065, 896, 1065,
    895, 1066, 895, 2045, 1869, 1044, 3844,
};

static void test_codes_match_the_remote(void)
{
    for (size_t i = 0; i < ARRAY_LEN(RECORDED); i++) {
        TEST_ASSERT_EQUAL_HEX64_MESSAGE(RECORDED[i].code, ir_electra_code(&RECORDED[i].ac),
                                        RECORDED[i].press);
    }
}

static void test_timings_match_the_remote(void)
{
    uint32_t raw[IR_ELECTRA_RAW_MAX];
    size_t n = ir_electra_encode(RECORDED[0].code, raw);
    TEST_ASSERT_EQUAL(ARRAY_LEN(RECORDED_US), n);
    uint32_t sent = 0, seen = 0;
    for (size_t i = 0; i < n; i++) {
        /* the receiver moves each edge by up to about 200 us */
        TEST_ASSERT_UINT32_WITHIN(220, RECORDED_US[i], raw[i]);
        sent += raw[i];
        seen += RECORDED_US[i];
    }
    TEST_ASSERT_UINT32_WITHIN(500, seen, sent); /* 221.8 ms in all */
}

static void test_out_of_range_is_refused(void)
{
    ir_electra_t ac = {false, IR_ELECTRA_COOL, IR_ELECTRA_FAN_LOW, 24, false};
    ac.temp_c = 15;
    TEST_ASSERT_EQUAL_HEX64(0, ir_electra_code(&ac));
    ac.temp_c = 31;
    TEST_ASSERT_EQUAL_HEX64(0, ir_electra_code(&ac));
    ac.temp_c = 16;
    TEST_ASSERT_NOT_EQUAL(0, ir_electra_code(&ac));
    ac.temp_c = 30;
    TEST_ASSERT_NOT_EQUAL(0, ir_electra_code(&ac));
    ac.mode = (ir_electra_mode_t)0;
    TEST_ASSERT_EQUAL_HEX64(0, ir_electra_code(&ac));
    ac.mode = (ir_electra_mode_t)6;
    TEST_ASSERT_EQUAL_HEX64(0, ir_electra_code(&ac));
    ac.mode = IR_ELECTRA_COOL;
    ac.fan = (ir_electra_fan_t)4;
    TEST_ASSERT_EQUAL_HEX64(0, ir_electra_code(&ac));

    uint32_t raw[IR_ELECTRA_RAW_MAX];
    TEST_ASSERT_EQUAL(0, ir_electra_encode(1ull << 34, raw));
}

static void test_longest_frame_fits(void)
{
    /* all bits the same: no halves merge except next to the headers */
    uint32_t raw[IR_ELECTRA_RAW_MAX];
    TEST_ASSERT_EQUAL(IR_ELECTRA_RAW_MAX, ir_electra_encode(0, raw));
    size_t n = ir_electra_encode((1ull << 34) - 1, raw);
    TEST_ASSERT_TRUE(n > 0 && n <= IR_ELECTRA_RAW_MAX);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_codes_match_the_remote);
    RUN_TEST(test_timings_match_the_remote);
    RUN_TEST(test_out_of_range_is_refused);
    RUN_TEST(test_longest_frame_fits);
    return UNITY_END();
}
