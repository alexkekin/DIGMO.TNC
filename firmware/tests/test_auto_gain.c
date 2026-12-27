/* PC unit tests for app/audio/auto_gain. */
#include "auto_gain.h"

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

/* Feed n blocks; returns true if done on the last one (and never earlier). */
static bool feed(auto_gain_t *a, unsigned n, uint16_t peak, bool clipped, uint8_t *step)
{
    for (unsigned k = 0; k < n; k++) {
        bool done = auto_gain_block(a, peak, clipped, step);
        if (done) {
            CHECK(k == n - 1u);
            return true;
        }
    }
    return false;
}

static void test_auto_gain_silent_keeps(void)
{
    auto_gain_t a;
    uint8_t step = 9;
    auto_gain_start(&a, 2);
    CHECK(feed(&a, AUTO_GAIN_MEASURE_BLOCKS, 500u, false, &step));
    CHECK(step == 2u);
}

static void test_auto_gain_silent_flag(void)
{
    auto_gain_t a;
    uint8_t step = 9;
    auto_gain_start(&a, 2);
    CHECK(feed(&a, AUTO_GAIN_MEASURE_BLOCKS, 500u, false, &step));
    CHECK(a.silent);
    auto_gain_start(&a, 2);
    CHECK(!a.silent);
    CHECK(feed(&a, AUTO_GAIN_MEASURE_BLOCKS, 4000u, false, &step));
    CHECK(!a.silent);
}

static void test_auto_gain_up(void)
{
    auto_gain_t a;
    uint8_t step = 9;
    auto_gain_start(&a, 0);
    CHECK(feed(&a, AUTO_GAIN_MEASURE_BLOCKS, 3277u, false, &step));
    CHECK(step == 1u);
}

static void test_auto_gain_top(void)
{
    auto_gain_t a;
    uint8_t step = 9;
    auto_gain_start(&a, 0);
    CHECK(feed(&a, AUTO_GAIN_MEASURE_BLOCKS, 1000u, false, &step));
    CHECK(step == 3u); /* 1000 * 15 < 16384 <= 1000 * 31 */
}

static void test_auto_gain_hold(void)
{
    auto_gain_t a;
    uint8_t step = 9;
    auto_gain_start(&a, 2);
    CHECK(feed(&a, AUTO_GAIN_MEASURE_BLOCKS, 13107u, false, &step));
    CHECK(step == 2u);
}

static void test_auto_gain_down(void)
{
    auto_gain_t a;
    uint8_t step = 9;
    auto_gain_start(&a, 4);
    CHECK(feed(&a, AUTO_GAIN_MEASURE_BLOCKS, 30000u, false, &step));
    CHECK(step == 3u); /* 30000 * 15 / 31 < 16384 <= 30000 */
}

static void test_auto_gain_clip_steps_down(void)
{
    auto_gain_t a;
    uint8_t step = 9;
    auto_gain_start(&a, 3);
    CHECK(!feed(&a, AUTO_GAIN_MEASURE_BLOCKS, 32768u, true, &step));
    CHECK(step == 2u);
    CHECK(!feed(&a, AUTO_GAIN_SETTLE_BLOCKS, 32768u, true, &step)); /* settling is not measured */
    CHECK(feed(&a, AUTO_GAIN_MEASURE_BLOCKS, 8000u, false, &step));
    CHECK(step == 2u);
}

static void test_auto_gain_clip_at_zero(void)
{
    auto_gain_t a;
    uint8_t step = 9;
    auto_gain_start(&a, 0);
    CHECK(feed(&a, AUTO_GAIN_MEASURE_BLOCKS, 32768u, true, &step));
    CHECK(step == 0u);
}

int main(void)
{
    test_auto_gain_silent_keeps();
    test_auto_gain_silent_flag();
    test_auto_gain_up();
    test_auto_gain_top();
    test_auto_gain_hold();
    test_auto_gain_down();
    test_auto_gain_clip_steps_down();
    test_auto_gain_clip_at_zero();
    if (g_failures) {
        printf("%d check(s) failed\n", g_failures);
        return EXIT_FAILURE;
    }
    printf("all auto_gain tests passed\n");
    return EXIT_SUCCESS;
}
