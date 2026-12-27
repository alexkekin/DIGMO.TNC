/* PC unit tests for app/mac/csma. */
#include "csma.h"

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

#define SEED 12345u

static void test_full_duplex_keys_now(void)
{
    csma_t c;
    const csma_params_t p = { 0, 10, true };
    csma_init(&c, SEED);
    csma_reset(&c);
    CHECK(csma_block(&c, &p, true));
}

static void test_waits_for_dcd(void)
{
    csma_t c;
    const csma_params_t p = { 255, 10, false };
    csma_init(&c, SEED);
    csma_reset(&c);
    for (int i = 0; i < 50; i++) {
        CHECK(!csma_block(&c, &p, true));
    }
    CHECK(csma_block(&c, &p, false));
}

static void test_persist_255_first_slot(void)
{
    csma_t c;
    const csma_params_t p = { 255, 10, false };
    csma_init(&c, SEED);
    csma_reset(&c);
    CHECK(csma_block(&c, &p, false));
    CHECK(c.deferrals == 0);
}

static void test_slot_spacing(void)
{
    csma_t c;
    const csma_params_t p = { 0, 3, false };
    csma_init(&c, SEED);
    csma_reset(&c);
    int draws[16];
    int nd = 0;
    bool keyed = false;
    for (int b = 0; b < 300 && !keyed; b++) {
        uint32_t before = c.deferrals;
        keyed = csma_block(&c, &p, false);
        if (keyed || c.deferrals != before) {
            if (nd < 16) {
                draws[nd++] = b;
            }
        }
    }
    CHECK(nd >= 2);
    CHECK(draws[0] == 0);
    for (int i = 1; i < nd; i++) {
        CHECK(draws[i] - draws[i - 1] == 30);
    }
}

static void test_persist_0_rate(void)
{
    csma_t c;
    const csma_params_t p = { 0, 0, false };
    int keys = 0;
    csma_init(&c, SEED);
    csma_reset(&c);
    for (int b = 0; b < 25600; b++) {
        if (csma_block(&c, &p, false)) {
            keys++;
            csma_reset(&c);
        }
    }
    CHECK(keys >= 50 && keys <= 150);
}

static void test_dcd_resets_slot(void)
{
    csma_t c;
    const csma_params_t p = { 0, 10, false };
    csma_init(&c, SEED);
    csma_reset(&c);
    bool keyed = csma_block(&c, &p, false); /* block 0: draw */
    if (keyed) {
        return; /* r == 0 with this seed: nothing to check */
    }
    CHECK(c.deferrals == 1);
    for (int i = 0; i < 5; i++) {
        CHECK(!csma_block(&c, &p, true));
    }
    keyed = csma_block(&c, &p, false); /* first clear block: draws again */
    CHECK(keyed || c.deferrals == 2);
}

static void test_seed_zero_still_random(void)
{
    csma_t c;
    const csma_params_t p = { 0, 0, false };
    int keys = 0;
    csma_init(&c, 0);
    csma_reset(&c);
    for (int b = 0; b < 25600; b++) {
        if (csma_block(&c, &p, false)) {
            keys++;
            csma_reset(&c);
        }
    }
    CHECK(keys >= 50 && keys <= 150);
}

int main(void)
{
    test_full_duplex_keys_now();
    test_waits_for_dcd();
    test_persist_255_first_slot();
    test_slot_spacing();
    test_persist_0_rate();
    test_dcd_resets_slot();
    test_seed_zero_still_random();
    if (g_failures) {
        printf("%d check(s) failed\n", g_failures);
        return EXIT_FAILURE;
    }
    printf("all csma tests passed\n");
    return EXIT_SUCCESS;
}
