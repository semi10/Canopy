/* Which bond goes when a fifth device pairs (System ADR-013). */
#include "bond_list.h"
#include "unity.h"

void setUp(void) {}
void tearDown(void) {}

static bond_id_t dev(uint8_t n) { return (bond_id_t){.type = 0, .addr = {n, 2, 3, 4, 5, 6}}; }

static bond_list_t with(int n) /* device n connected last, device 1 first */
{
    bond_list_t l = {0};
    for (int i = 1; i <= n; i++) {
        bond_id_t d = dev((uint8_t)i);
        TEST_ASSERT_TRUE(bond_list_touch(&l, &d));
    }
    return l;
}

/* ctx: a bit per connected device number */
static bool conn(const bond_id_t *id, void *ctx) { return *(unsigned *)ctx & (1u << id->addr[0]); }

static void test_touch_moves_to_the_front(void)
{
    bond_list_t l = with(3);
    bond_id_t d = dev(1);
    TEST_ASSERT_TRUE(bond_list_touch(&l, &d));
    TEST_ASSERT_EQUAL(3, l.n);
    TEST_ASSERT_EQUAL(1, l.id[0].addr[0]);
    TEST_ASSERT_EQUAL(3, l.id[1].addr[0]);
    TEST_ASSERT_EQUAL(2, l.id[2].addr[0]);
    TEST_ASSERT_FALSE(bond_list_touch(&l, &d)); /* already first: nothing to save */
}

/* The C6 closes the pairing window for a device not on the list: a new one, or one
 * whose old bond was removed because it pairs again. */
static void test_has_tells_a_new_pairing_from_a_reconnect(void)
{
    bond_list_t l = with(2);
    bond_id_t known = dev(1), other = dev(3);
    TEST_ASSERT_TRUE(bond_list_has(&l, &known));
    TEST_ASSERT_FALSE(bond_list_has(&l, &other));
    TEST_ASSERT_TRUE(bond_list_remove(&l, &known));
    TEST_ASSERT_FALSE(bond_list_has(&l, &known));
}

static void test_four_bonds_drop_none(void)
{
    bond_list_t l = with(4);
    unsigned c = 0;
    TEST_ASSERT_EQUAL(-1, bond_list_victim(&l, BOND_KEEP, conn, &c));
}

static void test_fifth_drops_the_least_recent(void)
{
    bond_list_t l = with(4);
    bond_id_t d = dev(1);
    bond_list_touch(&l, &d); /* 1 connected again: 2 is now the oldest */
    d = dev(5);
    bond_list_touch(&l, &d);
    unsigned c = 1u << 5;
    int v = bond_list_victim(&l, BOND_KEEP, conn, &c);
    TEST_ASSERT_EQUAL(2, l.id[v].addr[0]);
}

static void test_a_connected_device_is_never_dropped(void)
{
    bond_list_t l = with(5);
    unsigned c = 1u << 5 | 1u << 1; /* the new one, and the oldest */
    int v = bond_list_victim(&l, BOND_KEEP, conn, &c);
    TEST_ASSERT_EQUAL(2, l.id[v].addr[0]);
    c = ~0u;
    TEST_ASSERT_EQUAL(-1, bond_list_victim(&l, BOND_KEEP, conn, &c));
}

static void test_the_address_type_counts(void)
{
    bond_list_t l = with(1);
    bond_id_t d = dev(1);
    d.type = 1;
    TEST_ASSERT_TRUE(bond_list_touch(&l, &d));
    TEST_ASSERT_EQUAL(2, l.n);
}

static void test_sync_follows_the_store(void)
{
    bond_list_t l = with(3);                      /* 3 2 1 */
    bond_id_t stored[] = {dev(1), dev(7), dev(3)}; /* 2 is gone, 7 unknown */
    TEST_ASSERT_TRUE(bond_list_sync(&l, stored, 3));
    TEST_ASSERT_EQUAL(3, l.n);
    TEST_ASSERT_EQUAL(3, l.id[0].addr[0]);
    TEST_ASSERT_EQUAL(1, l.id[1].addr[0]);
    TEST_ASSERT_EQUAL(7, l.id[2].addr[0]);
    TEST_ASSERT_FALSE(bond_list_sync(&l, stored, 3));
    TEST_ASSERT_TRUE(bond_list_sync(&l, stored, 0));
    TEST_ASSERT_EQUAL(0, l.n);
}

static void test_a_full_list_stays_in_bounds(void)
{
    bond_list_t l = with(5);
    bond_id_t d = dev(6);
    TEST_ASSERT_TRUE(bond_list_touch(&l, &d));
    TEST_ASSERT_EQUAL(BOND_SLOTS, l.n);
    TEST_ASSERT_EQUAL(6, l.id[0].addr[0]);
    TEST_ASSERT_EQUAL(2, l.id[4].addr[0]);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_touch_moves_to_the_front);
    RUN_TEST(test_has_tells_a_new_pairing_from_a_reconnect);
    RUN_TEST(test_four_bonds_drop_none);
    RUN_TEST(test_fifth_drops_the_least_recent);
    RUN_TEST(test_a_connected_device_is_never_dropped);
    RUN_TEST(test_the_address_type_counts);
    RUN_TEST(test_sync_follows_the_store);
    RUN_TEST(test_a_full_list_stays_in_bounds);
    return UNITY_END();
}
