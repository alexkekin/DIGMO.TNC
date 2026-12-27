/* PC unit tests for app/audio/adc_conv. */
#include "adc_conv.h"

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

static void test_conversion(void)
{
    adc_level_t l;
    const uint16_t in[3] = { 2048, 2049, 2047 };
    int16_t out[3];
    adc_level_init(&l);
    adc_conv_block(in, out, 3, &l);
    CHECK(out[0] == 0);
    CHECK(out[1] == 16);
    CHECK(out[2] == -16);
    CHECK(l.clipped == 0);
}

static void test_extremes_and_peak(void)
{
    adc_level_t l;
    const uint16_t in[2] = { 0, 4095 };
    int16_t out[2];
    adc_level_init(&l);
    adc_conv_block(in, out, 2, &l);
    CHECK(out[0] == -32768);
    CHECK(out[1] == 32752);
    CHECK(l.clipped == 2);
    CHECK(adc_level_take_peak(&l) == 32768);
    CHECK(adc_level_take_peak(&l) == 0);
}

static void test_clip_thresholds(void)
{
    adc_level_t l;
    const uint16_t in[4] = { 8, 9, 4086, 4087 };
    int16_t out[4];
    adc_level_init(&l);
    adc_conv_block(in, out, 4, &l);
    CHECK(l.clipped == 2);
}

static void test_clipped_accumulates(void)
{
    adc_level_t l;
    const uint16_t in[2] = { 0, 2048 };
    int16_t out[2];
    adc_level_init(&l);
    adc_conv_block(in, out, 2, &l);
    adc_conv_block(in, out, 2, &l);
    CHECK(l.clipped == 2);
}

static void test_peak_across_blocks(void)
{
    adc_level_t l;
    const uint16_t a[1] = { 2048 + 100 };
    const uint16_t b[1] = { 2048 - 200 };
    int16_t out[1];
    adc_level_init(&l);
    adc_conv_block(a, out, 1, &l);
    adc_conv_block(b, out, 1, &l);
    CHECK(adc_level_take_peak(&l) == 3200);
}

int main(void)
{
    test_conversion();
    test_extremes_and_peak();
    test_clip_thresholds();
    test_clipped_accumulates();
    test_peak_across_blocks();
    if (g_failures) {
        printf("%d check(s) failed\n", g_failures);
        return EXIT_FAILURE;
    }
    printf("all adc_conv tests passed\n");
    return EXIT_SUCCESS;
}
