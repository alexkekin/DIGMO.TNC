/* PC unit tests for app/audio/twist_meter. */
#include "twist_meter.h"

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

static int16_t be(const uint8_t *p)
{
    return (int16_t)((p[0] << 8) | p[1]);
}

static bool run(twist_meter_t *t, float mark, float space, bool dcd, uint8_t out[4])
{
    for (unsigned b = 1; b <= TWIST_METER_BLOCKS; b++) {
        for (unsigned i = 0; i < 48u; i++) {
            twist_meter_sample(t, mark, space, dcd);
        }
        bool done = twist_meter_block(t, out);
        if (done) {
            CHECK(b == TWIST_METER_BLOCKS);
            return true;
        }
    }
    return false;
}

static void test_twist_levels(void)
{
    twist_meter_t t;
    uint8_t out[4];
    twist_meter_start(&t);
    CHECK(run(&t, 16384.0f, 8192.0f, true, out));
    int m = be(&out[0]), s = be(&out[2]);
    printf("  mark %d space %d (dB*256)\n", m, s);
    CHECK(m >= -1544 && m <= -1538);
    CHECK(s >= -3086 && s <= -3080);
}

static void test_twist_no_dcd(void)
{
    twist_meter_t t;
    uint8_t out[4];
    twist_meter_start(&t);
    CHECK(run(&t, 16384.0f, 8192.0f, false, out));
    CHECK(out[0] == 0x80 && out[1] == 0x00 && out[2] == 0x80 && out[3] == 0x00);
}

static void test_twist_dcd_only(void)
{
    /* half the samples without DCD carry garbage that must not count */
    twist_meter_t t;
    uint8_t out[4];
    twist_meter_start(&t);
    bool done = false;
    for (unsigned b = 1; b <= TWIST_METER_BLOCKS && !done; b++) {
        for (unsigned i = 0; i < 48u; i++) {
            bool dcd = (b % 2u) == 0u;
            twist_meter_sample(&t, dcd ? 16384.0f : 30000.0f, dcd ? 16384.0f : 100.0f, dcd);
        }
        done = twist_meter_block(&t, out);
    }
    CHECK(done);
    CHECK(be(&out[0]) == be(&out[2]));
}

int main(void)
{
    test_twist_levels();
    test_twist_no_dcd();
    test_twist_dcd_only();
    if (g_failures) {
        printf("%d check(s) failed\n", g_failures);
        return EXIT_FAILURE;
    }
    printf("all twist_meter tests passed\n");
    return EXIT_SUCCESS;
}
