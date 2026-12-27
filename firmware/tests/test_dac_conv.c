/* PC unit tests for app/audio/dac_conv. */
#include "dac_conv.h"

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
    const int16_t in[6] = { 0, 32767, -32768, 16, -16, 15 };
    const uint16_t exp[6] = { 2048, 4095, 0, 2049, 2047, 2048 };
    uint16_t out[6];
    dac_conv_block(in, out, 6);
    for (int i = 0; i < 6; i++) {
        CHECK(out[i] == exp[i]);
    }
    CHECK(DAC_CONV_MID == 2048u);
}

int main(void)
{
    test_conversion();
    if (g_failures) {
        printf("%d check(s) failed\n", g_failures);
        return EXIT_FAILURE;
    }
    printf("all dac_conv tests passed\n");
    return EXIT_SUCCESS;
}
