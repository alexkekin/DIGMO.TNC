/* PC unit tests for app/rtos/frame_pool. */
#include "frame_pool.h"

#include <stdio.h>
#include <stdlib.h>

static int g_failures;

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            printf("%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond);  \
            g_failures++;                                                    \
        }                                                                    \
    } while (0)

static frame_pool_t pool;
static frame_slot_t slots[FRAME_POOL_MAX_SLOTS];

/* Takes every free slot; true iff exactly 8 distinct indices in 0..7, then -1. */
static bool get_all_distinct(void)
{
    bool seen[8u] = { false };
    for (unsigned i = 0; i < 8u; i++) {
        int s = frame_pool_get(&pool);
        if (s < 0 || s >= (int)8u || seen[s]) {
            return false;
        }
        seen[s] = true;
    }
    return frame_pool_get(&pool) == -1;
}

static void test_get_all_then_empty(void)
{
    frame_pool_init(&pool, slots, 8);
    CHECK(get_all_distinct());
}

static void test_put_returns_slot(void)
{
    frame_pool_init(&pool, slots, 8);
    CHECK(get_all_distinct());
    CHECK(frame_pool_put(&pool, 5));
    CHECK(frame_pool_get(&pool) == 5);
    CHECK(frame_pool_get(&pool) == -1);
}

static void test_put_invalid(void)
{
    frame_pool_init(&pool, slots, 8);
    CHECK(!frame_pool_put(&pool, 3)); /* already free */
    CHECK(!frame_pool_put(&pool, 8)); /* out of range */
    CHECK(get_all_distinct());
}

static void test_slot_storage(void)
{
    frame_pool_init(&pool, slots, 8);
    for (unsigned i = 0; i < 8u; i++) {
        for (unsigned j = i + 1u; j < 8u; j++) {
            const uint8_t *a = frame_pool_slot(&pool, i)->data;
            const uint8_t *b = frame_pool_slot(&pool, j)->data;
            CHECK(a != b);
            CHECK((a < b) ? (size_t)(b - a) >= KISS_MAX_DATA : (size_t)(a - b) >= KISS_MAX_DATA);
        }
    }
}

static void test_small_pool(void)
{
    frame_pool_init(&pool, slots, 4);
    bool seen[4] = { false };
    for (int i = 0; i < 4; i++) {
        int s = frame_pool_get(&pool);
        CHECK(s >= 0 && s < 4);
        if (s >= 0 && s < 4) {
            CHECK(!seen[s]);
            seen[s] = true;
        }
    }
    CHECK(frame_pool_get(&pool) == -1);
    CHECK(!frame_pool_put(&pool, 4));
}

int main(void)
{
    test_small_pool();
    test_get_all_then_empty();
    test_put_returns_slot();
    test_put_invalid();
    test_slot_storage();
    if (g_failures) {
        printf("%d check(s) failed\n", g_failures);
        return EXIT_FAILURE;
    }
    printf("all frame_pool tests passed\n");
    return EXIT_SUCCESS;
}
