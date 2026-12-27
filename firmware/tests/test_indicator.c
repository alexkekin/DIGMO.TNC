/* PC unit tests for app/ui/indicator. */
#include "indicator.h"

#include <stdio.h>
#include <stdlib.h>

static uint32_t g_now;
static bool g_hw[IND_LED_COUNT];   /* what the "hardware" currently shows */
static int g_writes;
static int g_failures;

static void fake_write(ind_led_t led, bool on) { g_hw[led] = on; g_writes++; }
static uint32_t fake_now(void) { return g_now; }

static const ind_port_t port = { fake_write, fake_now, NULL, NULL };

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            printf("%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond);  \
            g_failures++;                                                    \
        }                                                                    \
    } while (0)

static void reset(uint32_t start)
{
    g_now = start;
    g_writes = 0;
    for (int i = 0; i < IND_LED_COUNT; i++) {
        g_hw[i] = true;  /* make sure init really switches everything off */
    }
    ind_init(&port);
}

static void advance(uint32_t ms)
{
    /* tick every 10 ms like the firmware task */
    for (uint32_t t = 0; t < ms; t += 10) {
        g_now += (ms - t < 10) ? (ms - t) : 10;
        ind_tick();
    }
}

static void test_init_all_off(void)
{
    reset(0);
    for (int i = 0; i < IND_LED_COUNT; i++) {
        CHECK(!g_hw[i]);
        CHECK(!ind_is_on((ind_led_t)i));
    }
}

static void test_tx_follows_ptt(void)
{
    reset(0);
    ind_ptt(true);
    CHECK(g_hw[IND_LED_TX]);
    advance(5000);
    CHECK(g_hw[IND_LED_TX]);  /* steady, no timeout */
    ind_ptt(false);
    CHECK(!g_hw[IND_LED_TX]);
}

static void test_dcd_steady_while_receiving(void)
{
    reset(0);
    ind_dcd(true);
    advance(3000);
    CHECK(g_hw[IND_LED_DCD]);
    ind_dcd(false);
    CHECK(!g_hw[IND_LED_DCD]);
}

static void test_valid_frame_rx_200ms(void)
{
    reset(1000);
    ind_dcd(true);
    advance(120);
    ind_dcd(false);
    ind_frame(true);
    CHECK(!g_hw[IND_LED_DCD]);
    CHECK(g_hw[IND_LED_RX]);
    CHECK(!g_hw[IND_LED_ERROR]);
    advance(190);
    CHECK(g_hw[IND_LED_RX]);
    advance(10);
    CHECK(!g_hw[IND_LED_RX]);
}

static void test_bad_frame_error_500ms(void)
{
    reset(0);
    ind_frame(false);
    CHECK(g_hw[IND_LED_ERROR]);
    CHECK(!g_hw[IND_LED_RX]);
    advance(490);
    CHECK(g_hw[IND_LED_ERROR]);
    advance(10);
    CHECK(!g_hw[IND_LED_ERROR]);
}

static void test_retrigger_extends(void)
{
    reset(0);
    ind_frame(true);
    advance(150);
    ind_frame(true);          /* second frame restarts the 200 ms */
    advance(150);
    CHECK(g_hw[IND_LED_RX]);  /* 300 ms after the first frame, still on */
    advance(50);
    CHECK(!g_hw[IND_LED_RX]);
}

static void test_rx_and_error_independent(void)
{
    reset(0);
    ind_frame(false);
    advance(100);
    ind_frame(true);
    CHECK(g_hw[IND_LED_RX] && g_hw[IND_LED_ERROR]);
    advance(200);
    CHECK(!g_hw[IND_LED_RX]);
    CHECK(g_hw[IND_LED_ERROR]);
    advance(200);
    CHECK(!g_hw[IND_LED_ERROR]);
}

static void test_steady_cancels_nothing_else(void)
{
    reset(0);
    ind_frame(true);
    ind_ptt(true);            /* TX during the RX blink: both on */
    CHECK(g_hw[IND_LED_TX] && g_hw[IND_LED_RX]);
    advance(200);
    CHECK(!g_hw[IND_LED_RX]);
    CHECK(g_hw[IND_LED_TX]);
}

static void test_tick_counter_wraparound(void)
{
    reset(UINT32_MAX - 50);   /* off_at wraps past zero */
    ind_frame(true);
    advance(100);
    CHECK(g_hw[IND_LED_RX]);
    advance(100);
    CHECK(!g_hw[IND_LED_RX]);
}

static void test_override_mode_and_restore(void)
{
    reset(0);
    /* No-op outside override. */
    ind_override_leds(true, true, true);
    CHECK(!g_hw[IND_LED_DCD] && !g_hw[IND_LED_RX] && !g_hw[IND_LED_ERROR]);

    /* Live DCD and timed RX blink before entering override. */
    ind_dcd(true);
    ind_frame(true);
    CHECK(g_hw[IND_LED_DCD] && g_hw[IND_LED_RX]);

    ind_override(true);
    CHECK(!g_hw[IND_LED_TX] && !g_hw[IND_LED_DCD] && !g_hw[IND_LED_RX] && !g_hw[IND_LED_ERROR]);

    /* Override drives meter LEDs (TX stays off); normal calls do not clobber hardware pins. */
    ind_override_leds(false, true, false);
    CHECK(!g_hw[IND_LED_TX] && !g_hw[IND_LED_DCD] && g_hw[IND_LED_RX] && !g_hw[IND_LED_ERROR]);
    ind_dcd(false);
    ind_frame(false);
    advance(100);
    CHECK(!g_hw[IND_LED_TX] && !g_hw[IND_LED_DCD] && g_hw[IND_LED_RX] && !g_hw[IND_LED_ERROR]);

    /* Carrier arrives while overridden: logical DCD updates, hardware still shows meter. */
    ind_dcd(true);
    ind_override_leds(false, false, true);
    CHECK(!g_hw[IND_LED_DCD] && !g_hw[IND_LED_RX] && g_hw[IND_LED_ERROR]);

    /* Leaving override restores live DCD and clears RX/ERROR cleanly. */
    ind_override(false);
    CHECK(!g_hw[IND_LED_TX] && g_hw[IND_LED_DCD] && !g_hw[IND_LED_RX] && !g_hw[IND_LED_ERROR]);
    advance(600);
    CHECK(g_hw[IND_LED_DCD] && !g_hw[IND_LED_RX] && !g_hw[IND_LED_ERROR]);
}

int main(void)
{
    test_init_all_off();
    test_tx_follows_ptt();
    test_dcd_steady_while_receiving();
    test_valid_frame_rx_200ms();
    test_bad_frame_error_500ms();
    test_retrigger_extends();
    test_rx_and_error_independent();
    test_steady_cancels_nothing_else();
    test_tick_counter_wraparound();
    test_override_mode_and_restore();

    if (g_failures != 0) {
        printf("test_indicator: %d failure(s)\n", g_failures);
        return EXIT_FAILURE;
    }
    printf("test_indicator: all passed\n");
    return EXIT_SUCCESS;
}
