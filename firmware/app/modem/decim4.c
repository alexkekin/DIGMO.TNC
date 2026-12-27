#include "decim4.h"

#include <string.h>

#define MID (DECIM4_TAPS / 2)   /* centre tap, 16 */

/* Pair coefficients for the symmetric taps at distances j and 32 - j from the newest sample
 * (j = 1, 2, 3, 5, 6, 7, 9, 10, 11, 13, 14, 15; taps 0, 4, 8, ... are exactly zero). */
static const float k_pair_coef[12] = {
    -0.001336193f, -0.002621205f, -0.002733766f, 0.005833813f, 0.011612705f, 0.011286971f,
    -0.020296556f, -0.038076381f, -0.035897337f, 0.069373224f, 0.153944232f, 0.223615729f,
};
static const float k_centre_coef = 0.250589531f;

void decim4_init(decim4_t *d)
{
    memset(d, 0, sizeof *d);
}

static int16_t saturate(float v)
{
    if (v >= 32767.0f) {
        return 32767;
    }
    if (v <= -32768.0f) {
        return -32768;
    }
    return (int16_t)(v >= 0.0f ? v + 0.5f : v - 0.5f);
}

size_t decim4_process(decim4_t *d, const int16_t *in, size_t n, int16_t *out)
{
    size_t produced = 0;
    for (size_t k = 0; k < n; k++) {
        unsigned newest = d->pos;
        int16_t s = in[k];
        d->hist[newest] = s;
        d->hist[newest + DECIM4_TAPS] = s;
        d->pos = (uint8_t)(newest + 1u == DECIM4_TAPS ? 0u : newest + 1u);
        if (++d->phase < 4u) {
            continue;
        }
        d->phase = 0u;
        /* w[0..32] holds oldest..newest contiguously; int16 + int16 is exact in float. */
        const int16_t *w = &d->hist[newest + 1u];
        float acc = k_centre_coef * (float)w[MID];
        acc += k_pair_coef[0]  * (float)((int32_t)w[31] + w[1]);
        acc += k_pair_coef[1]  * (float)((int32_t)w[30] + w[2]);
        acc += k_pair_coef[2]  * (float)((int32_t)w[29] + w[3]);
        acc += k_pair_coef[3]  * (float)((int32_t)w[27] + w[5]);
        acc += k_pair_coef[4]  * (float)((int32_t)w[26] + w[6]);
        acc += k_pair_coef[5]  * (float)((int32_t)w[25] + w[7]);
        acc += k_pair_coef[6]  * (float)((int32_t)w[23] + w[9]);
        acc += k_pair_coef[7]  * (float)((int32_t)w[22] + w[10]);
        acc += k_pair_coef[8]  * (float)((int32_t)w[21] + w[11]);
        acc += k_pair_coef[9]  * (float)((int32_t)w[19] + w[13]);
        acc += k_pair_coef[10] * (float)((int32_t)w[18] + w[14]);
        acc += k_pair_coef[11] * (float)((int32_t)w[17] + w[15]);
        out[produced++] = saturate(acc);
    }
    return produced;
}
