/* PC unit tests for app/audio/rx_meter. */
#include "rx_meter.h"

#include <limits.h>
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

/* Feed one full 100-block window of constant magnitude `amp` (alternating sign), returning true
 * when the window closes and writing the zone. */
static bool feed_window(rx_meter_t *m, int16_t amp, uint16_t raw_peak, bool clip_one_block,
                        rx_meter_zone_t *zone)
{
    int16_t buf[48];
    for (size_t i = 0; i < 48u; i++) {
        buf[i] = (i & 1u) ? (int16_t)-amp : amp;
    }
    bool closed = false;
    for (unsigned b = 0; b < RX_METER_WINDOW_BLOCKS; b++) {
        rx_meter_samples(m, buf, 48u);
        bool c = clip_one_block && (b == 10u);
        if (rx_meter_block(m, raw_peak, c, zone)) {
            CHECK(b == RX_METER_WINDOW_BLOCKS - 1u);
            closed = true;
        }
    }
    return closed;
}

static void check_leds(rx_meter_zone_t z, bool want_dcd, bool want_rx, bool want_err)
{
    bool dcd = !want_dcd, rx = !want_rx, err = !want_err;
    rx_meter_leds(z, &dcd, &rx, &err);
    CHECK(dcd == want_dcd);
    CHECK(rx == want_rx);
    CHECK(err == want_err);
}

static void test_zones_basic(void)
{
    rx_meter_t m;
    rx_meter_zone_t z = RX_METER_CLIP;

    rx_meter_init(&m);
    CHECK(feed_window(&m, 0, 0u, false, &z));
    CHECK(z == RX_METER_SILENT);
    check_leds(z, false, false, false);

    rx_meter_init(&m);
    CHECK(feed_window(&m, 1200, 3000u, false, &z)); /* rms_est = 1500 (4.6 % FS) */
    CHECK(z == RX_METER_LOW);
    check_leds(z, true, false, false);

    rx_meter_init(&m);
    CHECK(feed_window(&m, 4000, 12000u, false, &z)); /* rms_est = 5000 (15.3 % FS) */
    CHECK(z == RX_METER_OK);
    check_leds(z, false, true, false);

    rx_meter_init(&m);
    CHECK(feed_window(&m, 7000, 20000u, false, &z)); /* rms_est = 8750 (26.7 % FS) */
    CHECK(z == RX_METER_HIGH);
    check_leds(z, false, true, true);

    rx_meter_init(&m);
    CHECK(feed_window(&m, 9000, 25000u, false, &z)); /* rms_est = 11250 (34.3 % FS) */
    CHECK(z == RX_METER_CLIP);
    check_leds(z, false, false, true);
}

static void test_raw_peak_triggers_high_and_clip(void)
{
    rx_meter_t m;
    rx_meter_zone_t z = RX_METER_SILENT;

    rx_meter_init(&m);
    CHECK(feed_window(&m, 4000, 26000u, false, &z)); /* raw peak 79 % FS -> HIGH */
    CHECK(z == RX_METER_HIGH);

    rx_meter_init(&m);
    CHECK(feed_window(&m, 4000, 30000u, false, &z)); /* raw peak 91.5 % FS -> CLIP */
    CHECK(z == RX_METER_CLIP);
}

static void test_brief_clip_holds_400ms(void)
{
    rx_meter_t m;
    rx_meter_zone_t z = RX_METER_SILENT;

    rx_meter_init(&m);
    CHECK(feed_window(&m, 4000, 12000u, false, &z));
    CHECK(z == RX_METER_OK);

    /* One clipped block out of 100 while MAD stays in OK range. */
    CHECK(feed_window(&m, 4000, 12000u, true, &z));
    CHECK(z == RX_METER_CLIP);

    /* Held for 3 more clean OK windows (400 ms total). */
    for (unsigned w = 0; w < RX_METER_CLIP_HOLD_WIN - 1u; w++) {
        CHECK(feed_window(&m, 4000, 12000u, false, &z));
        CHECK(z == RX_METER_CLIP);
    }

    /* Next clean OK window drops back to OK. */
    CHECK(feed_window(&m, 4000, 12000u, false, &z));
    CHECK(z == RX_METER_OK);
}

static void test_hysteresis_no_chatter(void)
{
    rx_meter_t m;
    rx_meter_zone_t z = RX_METER_SILENT;

    /* Enter OK (rms_est = 5000 >= 2621), dip slightly below 2621 -> stay OK. */
    rx_meter_init(&m);
    CHECK(feed_window(&m, 4000, 10000u, false, &z));
    CHECK(z == RX_METER_OK);
    CHECK(feed_window(&m, 1920, 6000u, false, &z)); /* rms_est = 2400 (> 2200) */
    CHECK(z == RX_METER_OK);
    CHECK(feed_window(&m, 1600, 5000u, false, &z)); /* rms_est = 2000 (< 2200) -> LOW */
    CHECK(z == RX_METER_LOW);

    /* Dip slightly below LOW entry (655) -> stay LOW; below 550 -> SILENT. */
    CHECK(feed_window(&m, 480, 1500u, false, &z)); /* rms_est = 600 (> 550) */
    CHECK(z == RX_METER_LOW);
    CHECK(feed_window(&m, 400, 1200u, false, &z)); /* rms_est = 500 (< 550) */
    CHECK(z == RX_METER_SILENT);

    /* Enter HIGH (rms_est = 8750 >= 7209), dip slightly below 7209 -> stay HIGH; below 6055 -> OK. */
    CHECK(feed_window(&m, 7000, 18000u, false, &z));
    CHECK(z == RX_METER_HIGH);
    CHECK(feed_window(&m, 5200, 16000u, false, &z)); /* rms_est = 6500 (> 6055) */
    CHECK(z == RX_METER_HIGH);
    CHECK(feed_window(&m, 4400, 14000u, false, &z)); /* rms_est = 5500 (< 6055) */
    CHECK(z == RX_METER_OK);

    /* Enter CLIP via RMS (>= 10486), stay above RMS_CLIP_DN (8808) -> remains CLIP (keeps
     * re-arming clip_hold); drop below 8808 -> holds CLIP for 3 windows, then drops to HIGH. */
    CHECK(feed_window(&m, 9000, 22000u, false, &z)); /* rms_est = 11250 -> CLIP */
    CHECK(z == RX_METER_CLIP);
    CHECK(feed_window(&m, 7500, 20000u, false, &z)); /* rms_est = 9375 (> 8808) -> stays CLIP */
    CHECK(z == RX_METER_CLIP);
    for (unsigned w = 0; w < RX_METER_CLIP_HOLD_WIN - 1u; w++) {
        CHECK(feed_window(&m, 6400, 18000u, false, &z)); /* rms_est = 8000 (< 8808): clip_hold */
        CHECK(z == RX_METER_CLIP);
    }
    CHECK(feed_window(&m, 6400, 18000u, false, &z)); /* clip_hold expired -> HIGH */
    CHECK(z == RX_METER_HIGH);
}

static void test_int16_min_safe(void)
{
    rx_meter_t m;
    rx_meter_zone_t z = RX_METER_SILENT;
    int16_t buf[48];
    for (size_t i = 0; i < 48u; i++) {
        buf[i] = INT16_MIN;
    }
    rx_meter_init(&m);
    for (unsigned b = 0; b < RX_METER_WINDOW_BLOCKS; b++) {
        rx_meter_samples(&m, buf, 48u);
        (void)rx_meter_block(&m, 32768u, false, &z);
    }
    CHECK(z == RX_METER_CLIP);
}

int main(void)
{
    test_zones_basic();
    test_raw_peak_triggers_high_and_clip();
    test_brief_clip_holds_400ms();
    test_hysteresis_no_chatter();
    test_int16_min_safe();
    if (g_failures) {
        printf("test_rx_meter: %d failure(s)\n", g_failures);
        return EXIT_FAILURE;
    }
    printf("test_rx_meter: all passed\n");
    return EXIT_SUCCESS;
}
