/* PC unit tests for app/rtos/load_stats. */
#include "load_stats.h"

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

static void test_first_block_sets_avg(void)
{
    load_stats_t s;
    load_stats_init(&s);
    load_stats_block(&s, 1, 1600);
    CHECK(s.blocks == 1);
    CHECK(s.cycles_avg == 1600);
    CHECK(s.cycles_max == 1600);
    CHECK(s.overruns == 0);
}

static void test_avg_converges(void)
{
    load_stats_t s;
    load_stats_init(&s);
    load_stats_block(&s, 1, 1000);
    for (int i = 0; i < 200; i++) {
        load_stats_block(&s, 1, 2000);
    }
    CHECK(s.cycles_avg >= 1990 && s.cycles_avg <= 2000);
    CHECK(s.cycles_max == 2000);
}

static void test_max_holds(void)
{
    load_stats_t s;
    load_stats_init(&s);
    load_stats_block(&s, 1, 5000);
    load_stats_block(&s, 1, 100);
    CHECK(s.cycles_max == 5000);
}

static void test_overrun_counts_missed_blocks(void)
{
    load_stats_t s;
    load_stats_init(&s);
    load_stats_block(&s, 3, 100);
    CHECK(s.overruns == 2);
    CHECK(s.blocks == 1);
    load_stats_block(&s, 1, 100);
    CHECK(s.overruns == 2);
    CHECK(s.blocks == 2);
}

static void test_new_blocks_from_sequence(void)
{
    uint32_t last = 0;
    CHECK(load_stats_new_blocks(&last, 1) == 1);
    CHECK(load_stats_new_blocks(&last, 1) == 0); /* stale wake-up: block already processed */
    CHECK(load_stats_new_blocks(&last, 4) == 3); /* two blocks missed */
    CHECK(last == 4);
    last = 0xFFFFFFFFu;
    CHECK(load_stats_new_blocks(&last, 1) == 2); /* counter wrap */
}

static void test_avg_helper(void)
{
    uint32_t a = 0;
    load_stats_avg(&a, 1000u, true);
    CHECK(a == 1000u);
    load_stats_avg(&a, 2600u, false);
    CHECK(a == 1100u); /* + 1600/16 */
    load_stats_avg(&a, 1100u - 160u, false);
    CHECK(a == 1090u); /* - 160/16 */
}

int main(void)
{
    test_avg_helper();
    test_new_blocks_from_sequence();
    test_first_block_sets_avg();
    test_avg_converges();
    test_max_holds();
    test_overrun_counts_missed_blocks();
    if (g_failures) {
        printf("%d check(s) failed\n", g_failures);
        return EXIT_FAILURE;
    }
    printf("all load_stats tests passed\n");
    return EXIT_SUCCESS;
}
