/* PC unit tests for app/rtos/watchdog. */
#include "watchdog.h"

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

static void test_initially_not_fed(void)
{
    wd_init(WD_ALL_MASK);
    CHECK(!wd_take_all());
}

static void test_all_checked_in_feeds_once(void)
{
    wd_init(WD_ALL_MASK);
    wd_checkin(WD_MODEM);
    wd_checkin(WD_IO);
    CHECK(wd_take_all());
    CHECK(!wd_take_all()); /* bits were cleared by the successful take */
}

static void test_one_client_missing_blocks_feed(void)
{
    wd_init(WD_ALL_MASK);
    for (int i = 0; i < 3; i++) {
        wd_checkin(WD_IO);
        CHECK(!wd_take_all());
    }
    wd_checkin(WD_MODEM);
    CHECK(wd_take_all());
}

static void test_checkin_survives_partial_take(void)
{
    wd_init(WD_ALL_MASK);
    wd_checkin(WD_MODEM);
    CHECK(!wd_take_all()); /* must not clear the MODEM bit */
    wd_checkin(WD_IO);
    CHECK(wd_take_all());
}

static void test_required_io_only(void)
{
    wd_init(1u << WD_IO);
    wd_checkin(WD_IO);
    CHECK(wd_take_all());
    CHECK(!wd_take_all());
}

static void test_peek_does_not_clear(void)
{
    wd_init(WD_ALL_MASK);
    wd_checkin(WD_MODEM);
    CHECK(wd_peek() == 1u);
    CHECK(wd_peek() == 1u);
}

int main(void)
{
    test_required_io_only();
    test_peek_does_not_clear();
    test_initially_not_fed();
    test_all_checked_in_feeds_once();
    test_one_client_missing_blocks_feed();
    test_checkin_survives_partial_take();
    if (g_failures) {
        printf("%d check(s) failed\n", g_failures);
        return EXIT_FAILURE;
    }
    printf("all watchdog tests passed\n");
    return EXIT_SUCCESS;
}
