/* PC unit tests for app/kiss/kiss_link. */
#include "kiss_link.h"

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

/* Offer a frame at t, expect SEND, report the transfer started. */
static void send_at(kiss_link_t *l, uint32_t t)
{
    CHECK(kiss_link_offer(l, true, false, t) == KISS_LINK_SEND);
    kiss_link_tx_result(l, true, t);
}

static void test_send_when_idle(void)
{
    kiss_link_t l;
    kiss_link_init(&l);
    send_at(&l, 0);
    CHECK(l.stats.sent == 1);
    CHECK(l.in_flight);
}

static void test_drop_not_configured(void)
{
    kiss_link_t l;
    kiss_link_init(&l);
    CHECK(kiss_link_offer(&l, false, false, 0) == KISS_LINK_DROP);
    CHECK(l.stats.drop_unconfigured == 1);
    CHECK(!l.in_flight);
}

static void test_wait_while_in_flight(void)
{
    kiss_link_t l;
    kiss_link_init(&l);
    send_at(&l, 0);
    CHECK(kiss_link_offer(&l, true, false, 50) == KISS_LINK_WAIT);
    kiss_link_tx_complete(&l);
    CHECK(kiss_link_offer(&l, true, false, 51) == KISS_LINK_SEND);
}

static void test_stall_after_100ms(void)
{
    kiss_link_t l;
    kiss_link_init(&l);
    send_at(&l, 0);
    kiss_link_poll(&l, 99);
    CHECK(!l.stalled);
    kiss_link_poll(&l, 100);
    CHECK(l.stalled);
    CHECK(l.stats.stalls == 1);
    CHECK(l.stats.drop_stalled == 1);
    CHECK(kiss_link_offer(&l, true, false, 101) == KISS_LINK_DROP);
    CHECK(l.stats.drop_stalled == 2);
    kiss_link_tx_complete(&l);
    CHECK(kiss_link_offer(&l, true, false, 102) == KISS_LINK_SEND);
}

static void test_stall_counted_once(void)
{
    kiss_link_t l;
    kiss_link_init(&l);
    send_at(&l, 0);
    kiss_link_poll(&l, 100);
    kiss_link_poll(&l, 200);
    kiss_link_poll(&l, 300);
    CHECK(l.stats.stalls == 1);
    CHECK(l.stats.drop_stalled == 1);
}

static void test_tx_refused(void)
{
    kiss_link_t l;
    kiss_link_init(&l);
    CHECK(kiss_link_offer(&l, true, false, 0) == KISS_LINK_SEND);
    kiss_link_tx_result(&l, false, 0);
    CHECK(l.stats.drop_busy == 1);
    CHECK(!l.in_flight);
    CHECK(kiss_link_offer(&l, true, false, 1) == KISS_LINK_SEND);
}

static void test_reinit_clears(void)
{
    kiss_link_t l;
    kiss_link_init(&l);
    send_at(&l, 0);
    kiss_link_poll(&l, 150);
    CHECK(l.stalled);
    kiss_link_stats_t before = l.stats;
    kiss_link_reinit(&l);
    CHECK(l.stats.sent == before.sent && l.stats.stalls == before.stalls);
    CHECK(l.stats.drop_stalled == before.drop_stalled);
    CHECK(kiss_link_offer(&l, true, false, 151) == KISS_LINK_SEND);
}

static void test_stall_across_wrap(void)
{
    kiss_link_t l;
    kiss_link_init(&l);
    send_at(&l, 0xFFFFFFF0u);
    kiss_link_poll(&l, 0x00000010u);
    CHECK(!l.stalled);
    kiss_link_poll(&l, 0x00000054u);
    CHECK(l.stalled);
}

static void test_busy_endpoint_waits(void)
{
    kiss_link_t l;
    kiss_link_init(&l);
    /* endpoint busy with a transfer we do not track (started after a re-init) */
    CHECK(kiss_link_offer(&l, true, true, 0) == KISS_LINK_WAIT);
    CHECK(l.in_flight);
    kiss_link_poll(&l, 100);
    CHECK(l.stalled);
}

static void test_reinit_then_busy_endpoint(void)
{
    kiss_link_t l;
    kiss_link_init(&l);
    send_at(&l, 0);
    kiss_link_reinit(&l);
    /* a new transfer was started on the new configuration and is still running */
    CHECK(kiss_link_offer(&l, true, true, 5) == KISS_LINK_WAIT);
    CHECK(kiss_link_offer(&l, true, true, 50) == KISS_LINK_WAIT);
    kiss_link_tx_complete(&l);
    CHECK(kiss_link_offer(&l, true, false, 60) == KISS_LINK_SEND);
}

int main(void)
{
    test_send_when_idle();
    test_drop_not_configured();
    test_wait_while_in_flight();
    test_stall_after_100ms();
    test_stall_counted_once();
    test_tx_refused();
    test_reinit_clears();
    test_stall_across_wrap();
    test_busy_endpoint_waits();
    test_reinit_then_busy_endpoint();
    if (g_failures) {
        printf("%d check(s) failed\n", g_failures);
        return EXIT_FAILURE;
    }
    printf("all kiss_link tests passed\n");
    return EXIT_SUCCESS;
}
