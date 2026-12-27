/* PC tests for the log record and ring buffer (FW task 4.1, FW ADR-010). */
#include <stdlib.h>
#include <string.h>

#include "flashlog_record.h"
#include "flashlog_ring.h"
#include "unity.h"

/* ---- a simulated NOR flash: a write only clears bits, an erase sets a sector to 0xFF ---- */

typedef struct {
    uint8_t mem[FLASHLOG_MAX_SECTORS * FLASHLOG_SECTOR_SIZE];
    uint32_t sectors;
    unsigned overwrites; /* bytes written that were not blank: the ring must never do it */
    unsigned erases;
    /* Power cuts (FW task 4.2): the power goes after cut_bytes more bytes written, or at
     * the start of the cut_erases-th next erase (-1: never). Then every access fails. */
    long cut_bytes, cut_erases;
    bool power_lost;
    uint32_t rnd;
} sim_t;

static uint8_t sim_random(sim_t *f)
{
    f->rnd = f->rnd * 1103515245u + 12345u;
    return (uint8_t)(f->rnd >> 16);
}

static sim_t sim;
static flashlog_ring_t ring;

static int sim_read(void *ctx, uint32_t off, void *buf, uint32_t len)
{
    sim_t *f = ctx;
    TEST_ASSERT_TRUE_MESSAGE(off + len <= f->sectors * FLASHLOG_SECTOR_SIZE, "read past the end");
    if (f->power_lost) {
        return -1;
    }
    memcpy(buf, f->mem + off, len);
    return 0;
}

static int sim_write(void *ctx, uint32_t off, const void *buf, uint32_t len)
{
    sim_t *f = ctx;
    TEST_ASSERT_TRUE_MESSAGE(off + len <= f->sectors * FLASHLOG_SECTOR_SIZE, "write past the end");
    const uint8_t *p = buf;
    if (f->power_lost) {
        return -1;
    }
    for (uint32_t i = 0; i < len; i++) {
        if (f->mem[off + i] != 0xFF) {
            f->overwrites++;
        }
        if (f->cut_bytes == 0) {
            /* The power goes while this byte is programmed: some of its bits only. */
            f->mem[off + i] &= (uint8_t)(p[i] | sim_random(f));
            f->power_lost = true;
            return -1;
        }
        if (f->cut_bytes > 0) {
            f->cut_bytes--;
        }
        f->mem[off + i] &= p[i];
    }
    return 0;
}

static int sim_erase(void *ctx, uint32_t sector)
{
    sim_t *f = ctx;
    TEST_ASSERT_TRUE(sector < f->sectors);
    if (f->power_lost) {
        return -1;
    }
    uint8_t *m = f->mem + sector * FLASHLOG_SECTOR_SIZE;
    if (f->cut_erases == 0) {
        /* An erase cut short: each byte erased, left as it was, or anything in between. */
        for (uint32_t i = 0; i < FLASHLOG_SECTOR_SIZE; i++) {
            uint8_t r = sim_random(f);
            m[i] = r < 85 ? 0xFF : r < 170 ? m[i] : (uint8_t)(m[i] | sim_random(f));
        }
        f->power_lost = true;
        return -1;
    }
    if (f->cut_erases > 0) {
        f->cut_erases--;
    }
    memset(m, 0xFF, FLASHLOG_SECTOR_SIZE);
    f->erases++;
    return 0;
}

static flashlog_flash_t flash_of(sim_t *f)
{
    return (flashlog_flash_t){.ctx = f, .read = sim_read, .write = sim_write,
                              .erase_sector = sim_erase, .sectors = f->sectors};
}

static void sim_init(uint32_t sectors, uint8_t fill)
{
    memset(sim.mem, fill, sizeof sim.mem);
    sim.sectors = sectors;
    sim.overwrites = 0;
    sim.erases = 0;
    sim.cut_bytes = sim.cut_erases = -1;
    sim.power_lost = false;
    sim.rnd = 1;
}

static void open_ring(void)
{
    flashlog_flash_t f = flash_of(&sim);
    TEST_ASSERT_EQUAL(0, flashlog_ring_open(&ring, &f));
}

/* Append n test records whose data is their own seq, as a check. */
static void append_n(uint32_t n)
{
    for (uint32_t i = 0; i < n; i++) {
        flashlog_rec_t rec = {.time = 1000 + ring.next_seq, .data = ring.next_seq,
                              .type = FLASHLOG_TEST, .flags = FLASHLOG_FLAG_UNSYNCED};
        TEST_ASSERT_EQUAL(0, flashlog_ring_append(&ring, &rec));
        TEST_ASSERT_EQUAL_UINT32(rec.data, rec.seq);
    }
}

/* Read the whole log and check it holds seq oldest..newest, each once, in order. */
static uint32_t check_all(void)
{
    static flashlog_rec_t out[FLASHLOG_MAX_SECTORS * FLASHLOG_SLOTS];
    int n = flashlog_ring_read(&ring, 0, out, (int)(sizeof out / sizeof out[0]));
    TEST_ASSERT_TRUE(n >= 0);
    if (n == 0) {
        TEST_ASSERT_EQUAL_UINT32(0, ring.oldest_seq);
        return 0;
    }
    TEST_ASSERT_EQUAL_UINT32(ring.oldest_seq, out[0].seq);
    TEST_ASSERT_EQUAL_UINT32(ring.newest_seq, out[n - 1].seq);
    for (int i = 0; i < n; i++) {
        TEST_ASSERT_EQUAL_UINT32(ring.oldest_seq + (uint32_t)i, out[i].seq);
        TEST_ASSERT_EQUAL_UINT32(out[i].seq, out[i].data);
        TEST_ASSERT_EQUAL_UINT32(1000 + out[i].seq, out[i].time);
        TEST_ASSERT_EQUAL_UINT8(FLASHLOG_TEST, out[i].type);
    }
    TEST_ASSERT_EQUAL(0, sim.overwrites);
    return (uint32_t)n;
}

void setUp(void)
{
    sim_init(4, 0xFF);
    open_ring();
}

void tearDown(void) {}

/* ---- the record ---- */

static void test_crc_matches_the_standard_check_value(void)
{
    /* CRC-16/CCITT-FALSE of "123456789" is 0x29B1. */
    TEST_ASSERT_EQUAL_HEX16(0x29B1, flashlog_crc16((const uint8_t *)"123456789", 9));
}

static void test_record_round_trip_is_little_endian(void)
{
    flashlog_rec_t r = {.seq = 0x01020304, .time = 0x0A0B0C0D, .data = 0xDEADBEEF,
                        .type = FLASHLOG_SAMPLE, .flags = 0x05};
    uint8_t b[FLASHLOG_REC_SIZE];
    flashlog_rec_encode(&r, b);
    TEST_ASSERT_EQUAL_HEX8(0x04, b[0]);
    TEST_ASSERT_EQUAL_HEX8(0x01, b[3]);
    TEST_ASSERT_EQUAL_HEX8(0x0D, b[4]);
    TEST_ASSERT_EQUAL_HEX8(0xEF, b[8]);
    TEST_ASSERT_EQUAL_HEX8(FLASHLOG_SAMPLE, b[12]);
    TEST_ASSERT_EQUAL_HEX8(0x05, b[13]);
    flashlog_rec_t d;
    TEST_ASSERT_TRUE(flashlog_rec_decode(b, &d));
    TEST_ASSERT_EQUAL_MEMORY(&r, &d, sizeof r);
}

static void test_blank_zero_and_damaged_slots_do_not_decode(void)
{
    uint8_t b[FLASHLOG_REC_SIZE];
    flashlog_rec_t d;
    memset(b, 0xFF, sizeof b);
    TEST_ASSERT_TRUE(flashlog_slot_blank(b));
    TEST_ASSERT_FALSE(flashlog_rec_decode(b, &d));
    memset(b, 0x00, sizeof b);
    TEST_ASSERT_FALSE(flashlog_rec_decode(b, &d));
    flashlog_rec_t r = {.seq = 7, .time = 1, .data = 1500, .type = FLASHLOG_SAMPLE};
    for (int byte = 0; byte < FLASHLOG_REC_SIZE; byte++) {
        flashlog_rec_encode(&r, b);
        b[byte] ^= 0x10;
        TEST_ASSERT_FALSE(flashlog_rec_decode(b, &d));
    }
}

static void test_sample_status_sits_in_flags_bits_1_to_3(void)
{
    flashlog_rec_t r = {.flags = FLASHLOG_FLAG_UNSYNCED | flashlog_status_flags(FLASHLOG_ST_FAILED)};
    TEST_ASSERT_EQUAL_HEX8(0x0D, r.flags);
    TEST_ASSERT_EQUAL(FLASHLOG_ST_FAILED, flashlog_status(&r));
}

/* ---- the ring ---- */

static void test_empty_log(void)
{
    TEST_ASSERT_EQUAL_UINT32(1, ring.next_seq);
    TEST_ASSERT_EQUAL_UINT32(0, ring.oldest_seq);
    TEST_ASSERT_EQUAL_UINT32(0, ring.newest_seq);
    TEST_ASSERT_EQUAL_UINT32(0, check_all());
}

static void test_garbage_flash_reads_as_empty(void)
{
    sim_init(4, 0x5A); /* never erased: no sector has a header */
    open_ring();
    TEST_ASSERT_EQUAL_UINT32(0, check_all());
    append_n(3);
    TEST_ASSERT_EQUAL_UINT32(3, check_all());
}

static void test_records_read_back_and_survive_a_reopen(void)
{
    append_n(10);
    TEST_ASSERT_EQUAL_UINT32(10, check_all());
    open_ring();
    TEST_ASSERT_EQUAL_UINT32(1, ring.oldest_seq);
    TEST_ASSERT_EQUAL_UINT32(10, ring.newest_seq);
    TEST_ASSERT_EQUAL_UINT32(11, ring.next_seq);
    append_n(5);
    TEST_ASSERT_EQUAL_UINT32(15, check_all());
}

static void test_a_full_sector_moves_on_to_the_next(void)
{
    append_n(FLASHLOG_SLOTS - 1); /* sector 0 full */
    TEST_ASSERT_EQUAL_UINT32(0, ring.head_sector);
    open_ring(); /* reopen at the boundary */
    append_n(1);
    TEST_ASSERT_EQUAL_UINT32(1, ring.head_sector);
    TEST_ASSERT_EQUAL_UINT32(FLASHLOG_SLOTS, check_all());
}

static void test_wrap_drops_the_oldest_sector(void)
{
    uint32_t cap = flashlog_ring_capacity(&ring); /* 4 sectors: 1020 */
    append_n(cap);
    TEST_ASSERT_EQUAL_UINT32(cap, check_all()); /* exactly full, nothing lost yet */
    append_n(1);                               /* enters sector 0 again: its 255 go */
    TEST_ASSERT_EQUAL_UINT32(FLASHLOG_SLOTS, ring.oldest_seq);
    TEST_ASSERT_EQUAL_UINT32(cap - (FLASHLOG_SLOTS - 1) + 1, check_all());
}

static void test_many_wraps_keep_order_across_reopens(void)
{
    for (int round = 0; round < 12; round++) {
        append_n(337); /* not a multiple of a sector */
        uint32_t n = check_all();
        open_ring();
        TEST_ASSERT_EQUAL_UINT32(n, check_all());
        TEST_ASSERT_EQUAL_UINT32(ring.newest_seq + 1, ring.next_seq);
    }
    TEST_ASSERT_EQUAL_UINT32(12 * 337, ring.newest_seq);
    uint32_t n = check_all();
    TEST_ASSERT_TRUE(n > flashlog_ring_capacity(&ring) - (FLASHLOG_SLOTS - 1));
    TEST_ASSERT_TRUE(n <= flashlog_ring_capacity(&ring));
}

static void test_the_real_size_wraps_twice(void)
{
    sim_init(FLASHLOG_MAX_SECTORS, 0xFF);
    open_ring();
    TEST_ASSERT_EQUAL_UINT32(16320, flashlog_ring_capacity(&ring));
    append_n(2 * 16320 + 100);
    uint32_t n = check_all();
    open_ring();
    TEST_ASSERT_EQUAL_UINT32(n, check_all());
    TEST_ASSERT_EQUAL_UINT32(2 * 16320 + 100, ring.newest_seq);
    /* Each sector erased about once a wrap. */
    TEST_ASSERT_TRUE(sim.erases <= 2 * FLASHLOG_MAX_SECTORS + 2);
}

static void test_read_from_a_sequence_number(void)
{
    append_n(1500); /* wraps the 4-sector ring */
    flashlog_rec_t out[5];
    uint32_t from = ring.oldest_seq + 300;
    TEST_ASSERT_EQUAL(5, flashlog_ring_read(&ring, from, out, 5));
    for (int i = 0; i < 5; i++) {
        TEST_ASSERT_EQUAL_UINT32(from + (uint32_t)i, out[i].seq);
    }
    TEST_ASSERT_EQUAL(0, flashlog_ring_read(&ring, ring.newest_seq + 1, out, 5));
    TEST_ASSERT_EQUAL(1, flashlog_ring_read(&ring, ring.newest_seq, out, 5));
    TEST_ASSERT_EQUAL(5, flashlog_ring_read(&ring, 1, out, 5)); /* long gone: the oldest */
    TEST_ASSERT_EQUAL_UINT32(ring.oldest_seq, out[0].seq);
}

static void test_erase_all_keeps_the_sequence_going(void)
{
    append_n(40);
    TEST_ASSERT_EQUAL(0, flashlog_ring_erase_all(&ring));
    TEST_ASSERT_EQUAL_UINT32(0, check_all());
    append_n(1);
    TEST_ASSERT_EQUAL_UINT32(41, ring.newest_seq);
    open_ring();
    TEST_ASSERT_EQUAL_UINT32(42, ring.next_seq);
}

static void test_a_sector_without_its_header_is_ignored(void)
{
    append_n(600); /* sectors 0, 1 full, sector 2 part-written */
    sim.mem[1 * FLASHLOG_SECTOR_SIZE + 14] ^= 0xFF; /* break sector 1's header */
    open_ring();
    flashlog_rec_t out[1];
    TEST_ASSERT_EQUAL(1, flashlog_ring_read(&ring, 256, out, 1));
    TEST_ASSERT_EQUAL_UINT32(511, out[0].seq); /* 256-510 are gone with the header */
    TEST_ASSERT_EQUAL_UINT32(600, ring.newest_seq);
}

/* ---- power cuts (FW task 4.2) ---- */

static sim_t snapshot;

/* With one cut, all of the last 3 sectors' worth survives but for the slot cut short. */
#define ONE_CUT_KEEP (3 * (FLASHLOG_SLOTS - 1) - 1)
/* After a cut in every boot, a few slots per sector are spent. */
#define MANY_CUTS_KEEP 600

/*
 * After a power cut and a reboot: every record read is genuine (its data is its seq)
 * and in order; the last `keep` acknowledged records are all there, with no hole;
 * nothing past the last acknowledged one but the one cut short; and writing goes on
 * without writing over a used slot. A record cut short spends a slot, so after many
 * cuts a sector holds fewer than 255 records and `keep` is lower.
 */
static void check_after_cut(uint32_t last_acked, uint32_t keep)
{
    static flashlog_rec_t out[FLASHLOG_MAX_SECTORS * FLASHLOG_SLOTS];
    sim.power_lost = false;
    sim.cut_bytes = sim.cut_erases = -1;
    unsigned overwrites = sim.overwrites;
    open_ring();
    int n = flashlog_ring_read(&ring, 0, out, (int)(sizeof out / sizeof out[0]));
    TEST_ASSERT_TRUE(n > 0);
    uint32_t keep_from = last_acked > keep ? last_acked - keep + 1 : 1;
    uint32_t expect = keep_from;
    for (int i = 0; i < n; i++) {
        /* The one record cut short may come back with its content wrong, if its seq got
         * written and its CRC happens to match (1 in 65 536, FW ADR-010); only as the
         * newest. */
        if (out[i].seq == last_acked + 1 && i == n - 1) {
            continue;
        }
        TEST_ASSERT_EQUAL_UINT32_MESSAGE(out[i].seq, out[i].data, "an invented record");
        if (i > 0) {
            TEST_ASSERT_TRUE_MESSAGE(out[i].seq > out[i - 1].seq, "out of order");
        }
        if (out[i].seq >= keep_from && out[i].seq <= last_acked) {
            TEST_ASSERT_EQUAL_UINT32_MESSAGE(expect, out[i].seq, "an acknowledged record lost");
            expect++;
        } else if (out[i].seq > keep_from && i > 0) {
            TEST_ASSERT_EQUAL_UINT32_MESSAGE(out[i - 1].seq + 1, out[i].seq, "a hole");
        }
    }
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(last_acked + 1, expect, "the newest acknowledged lost");
    TEST_ASSERT_TRUE(ring.newest_seq == last_acked || ring.newest_seq == last_acked + 1);
    append_n(300); /* goes on, across the next sector too */
    TEST_ASSERT_EQUAL_UINT32(overwrites, sim.overwrites);
    n = flashlog_ring_read(&ring, last_acked, out, (int)(sizeof out / sizeof out[0]));
    for (int i = 1; i < n; i++) {
        TEST_ASSERT_EQUAL_UINT32(out[i - 1].seq + 1, out[i].seq);
    }
}

/* Append until the power goes; return the last seq acknowledged. */
static uint32_t append_until_cut(uint32_t max)
{
    uint32_t last = ring.newest_seq;
    for (uint32_t i = 0; i < max; i++) {
        flashlog_rec_t rec = {.time = 1000 + ring.next_seq, .data = ring.next_seq,
                              .type = FLASHLOG_TEST, .flags = FLASHLOG_FLAG_UNSYNCED};
        if (flashlog_ring_append(&ring, &rec) != 0) {
            break;
        }
        last = rec.seq;
    }
    return last;
}

/* A cut at every byte of 300 appends that cross a wrap (two sectors entered). */
static void test_a_cut_at_any_byte_of_a_write(void)
{
    append_n(1000); /* the 4-sector ring holds 1020: the wrap comes within the next 300 */
    snapshot = sim;
    long total = 300 * FLASHLOG_REC_SIZE + 2 * FLASHLOG_REC_SIZE; /* records and 2 headers */
    for (long cut = 0; cut <= total; cut++) {
        sim = snapshot;
        sim.rnd = (uint32_t)cut + 7;
        open_ring();
        sim.cut_bytes = cut;
        uint32_t last = append_until_cut(300);
        check_after_cut(last, ONE_CUT_KEEP);
    }
}

static void test_a_cut_during_an_erase(void)
{
    append_n(1000);
    snapshot = sim;
    for (long e = 0; e < 2; e++) {      /* the 1st or the 2nd erase of the next 300 appends */
        for (uint32_t seed = 1; seed <= 25; seed++) {
            sim = snapshot;
            sim.rnd = seed * 2654435761u;
            open_ring();
            sim.cut_erases = e;
            uint32_t last = append_until_cut(300);
            check_after_cut(last, ONE_CUT_KEEP);
        }
    }
}

static void test_a_cut_in_the_first_sector_of_an_empty_log(void)
{
    snapshot = sim;
    for (long cut = 0; cut <= 5 * FLASHLOG_REC_SIZE; cut++) {
        sim = snapshot;
        open_ring();
        sim.cut_bytes = cut;
        uint32_t last = append_until_cut(4);
        sim.power_lost = false;
        sim.cut_bytes = -1;
        open_ring();
        TEST_ASSERT_TRUE(ring.newest_seq == last || ring.newest_seq == last + 1);
        append_n(3);
        TEST_ASSERT_EQUAL(0, sim.overwrites);
        check_all();
    }
}

static void test_cuts_one_after_another(void)
{
    /* Many boots, each cut short somewhere: the log stays whole and in order. */
    for (uint32_t boot = 0; boot < 200; boot++) {
        sim.rnd = boot * 7919u + 1;
        open_ring();
        sim.cut_bytes = (long)(sim_random(&sim) % 64) * 37 + sim_random(&sim) % 16;
        uint32_t last = append_until_cut(200);
        check_after_cut(last, MANY_CUTS_KEEP);
    }
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_crc_matches_the_standard_check_value);
    RUN_TEST(test_record_round_trip_is_little_endian);
    RUN_TEST(test_blank_zero_and_damaged_slots_do_not_decode);
    RUN_TEST(test_sample_status_sits_in_flags_bits_1_to_3);
    RUN_TEST(test_empty_log);
    RUN_TEST(test_garbage_flash_reads_as_empty);
    RUN_TEST(test_records_read_back_and_survive_a_reopen);
    RUN_TEST(test_a_full_sector_moves_on_to_the_next);
    RUN_TEST(test_wrap_drops_the_oldest_sector);
    RUN_TEST(test_many_wraps_keep_order_across_reopens);
    RUN_TEST(test_the_real_size_wraps_twice);
    RUN_TEST(test_read_from_a_sequence_number);
    RUN_TEST(test_erase_all_keeps_the_sequence_going);
    RUN_TEST(test_a_sector_without_its_header_is_ignored);
    RUN_TEST(test_a_cut_at_any_byte_of_a_write);
    RUN_TEST(test_a_cut_during_an_erase);
    RUN_TEST(test_a_cut_in_the_first_sector_of_an_empty_log);
    RUN_TEST(test_cuts_one_after_another);
    return UNITY_END();
}
