/* PC unit tests for app/ui/button. */
#include "button.h"

#include <stdint.h>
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

static void test_short_press_ignored(void)
{
    button_t b;
    button_init(&b, false);
    for (uint32_t t = 0; t < 1990u; t += 10u) {
        CHECK(!button_poll(&b, true, t));
    }
    for (uint32_t t = 1990u; t < 2500u; t += 10u) {
        CHECK(!button_poll(&b, false, t));
    }
}

static void test_bounce_ignored(void)
{
    button_t b;
    button_init(&b, false);
    for (uint32_t t = 0; t < 3000u; t += 10u) {
        bool p = ((t / 20u) & 1u) != 0u; /* flips every 20 ms (< 50 ms debounce) */
        CHECK(!button_poll(&b, p, t));
    }
}

static void test_long_press_fires_once_at_2000ms(void)
{
    button_t b;
    button_init(&b, false);
    int fires = 0;
    uint32_t fire_t = 0u;
    for (uint32_t t = 100u; t <= 5100u; t += 10u) {
        if (button_poll(&b, true, t)) {
            fires++;
            fire_t = t;
        }
    }
    CHECK(fires == 1);
    /* Press began at t=100, debounced at 150, >= 2000 ms hold fires at 2100..2150 ms. */
    CHECK(fire_t >= 2100u && fire_t <= 2150u);

    /* Release for 50 ms, then hold 2000 ms again -> fires a second time. */
    for (uint32_t t = 5110u; t <= 5200u; t += 10u) {
        CHECK(!button_poll(&b, false, t));
    }
    fires = 0;
    for (uint32_t t = 5210u; t <= 8000u; t += 10u) {
        if (button_poll(&b, true, t)) {
            fires++;
        }
    }
    CHECK(fires == 1);
}

static void test_startup_pressed_guard(void)
{
    button_t b;
    button_init(&b, true);
    for (uint32_t t = 0u; t < 5000u; t += 10u) {
        CHECK(!button_poll(&b, true, t));
    }
    /* Release for 60 ms -> armed; next 2000 ms hold fires once. */
    for (uint32_t t = 5000u; t < 5060u; t += 10u) {
        CHECK(!button_poll(&b, false, t));
    }
    int fires = 0;
    for (uint32_t t = 5060u; t <= 7500u; t += 10u) {
        if (button_poll(&b, true, t)) {
            fires++;
        }
    }
    CHECK(fires == 1);
}

static void test_tick_wrap(void)
{
    button_t b;
    button_init(&b, false);
    uint32_t t = UINT32_MAX - 500u;
    int fires = 0;
    for (unsigned step = 0; step < 300u; step++) {
        if (button_poll(&b, true, t)) {
            fires++;
        }
        t += 10u;
    }
    CHECK(fires == 1);
}

int main(void)
{
    test_short_press_ignored();
    test_bounce_ignored();
    test_long_press_fires_once_at_2000ms();
    test_startup_pressed_guard();
    test_tick_wrap();
    if (g_failures) {
        printf("test_button: %d failure(s)\n", g_failures);
        return EXIT_FAILURE;
    }
    printf("test_button: all passed\n");
    return EXIT_SUCCESS;
}
