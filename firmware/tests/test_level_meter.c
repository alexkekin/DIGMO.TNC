/* PC unit tests for app/audio/level_meter. */
#include "level_meter.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_failures;

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            printf("%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond);  \
            g_failures++;                                                    \
        }                                                                    \
    } while (0)

static uint16_t be(const uint8_t *p)
{
    return (uint16_t)((p[0] << 8) | p[1]);
}

static void test_level_constant(void)
{
    level_meter_t lm;
    level_meter_init(&lm);
    uint16_t b[48];
    for (unsigned i = 0; i < 48u; i++) {
        b[i] = 2048u;
    }
    for (unsigned k = 1; k <= LEVEL_METER_BLOCKS; k++) {
        bool done = level_meter_block(&lm, b, 48);
        CHECK(done == (k == LEVEL_METER_BLOCKS));
    }
    CHECK(be(&lm.out[0]) == 0u);
    CHECK(be(&lm.out[2]) == (2048u << 4));
    CHECK(be(&lm.out[4]) == (2048u << 4));
    CHECK(be(&lm.out[6]) == (2048u << 4));
}

static void test_level_ramp(void)
{
    level_meter_t lm;
    level_meter_init(&lm);
    uint16_t b[48];
    for (unsigned k = 0; k < LEVEL_METER_BLOCKS; k++) {
        for (unsigned i = 0; i < 48u; i++) {
            b[i] = (uint16_t)(1000u + (2000u * (k * 48u + i)) / (LEVEL_METER_BLOCKS * 48u - 1u));
        }
        (void)level_meter_block(&lm, b, 48);
    }
    CHECK(be(&lm.out[4]) == (1000u << 4));
    CHECK(be(&lm.out[6]) == (3000u << 4));
    CHECK(be(&lm.out[0]) == (2000u << 4));
    uint16_t avg = be(&lm.out[2]) >> 4;
    CHECK(avg >= 1998u && avg <= 2002u);
}

static void test_level_windows(void)
{
    level_meter_t lm;
    level_meter_init(&lm);
    uint16_t lo[48], hi[48];
    for (unsigned i = 0; i < 48u; i++) {
        lo[i] = 100u;
        hi[i] = 4000u;
    }
    unsigned done = 0;
    for (unsigned k = 0; k < 3u * LEVEL_METER_BLOCKS; k++) {
        if (level_meter_block(&lm, k < LEVEL_METER_BLOCKS ? hi : lo, 48)) {
            done++;
            if (done == 2u) { /* window 2 sees only the low level */
                CHECK(be(&lm.out[6]) == (100u << 4));
                CHECK(be(&lm.out[0]) == 0u);
            }
        }
    }
    CHECK(done == 3u);
}

int main(void)
{
    test_level_constant();
    test_level_ramp();
    test_level_windows();
    if (g_failures) {
        printf("%d check(s) failed\n", g_failures);
        return EXIT_FAILURE;
    }
    printf("all level_meter tests passed\n");
    return EXIT_SUCCESS;
}
