#include "adc_conv.h"

void adc_level_init(adc_level_t *l)
{
    l->clipped = 0;
    l->peak = 0;
}

void adc_conv_block(const uint16_t *in, int16_t *out, size_t n, adc_level_t *l)
{
    uint32_t clipped = 0;
    uint16_t peak = l->peak;
    for (size_t i = 0; i < n; i++) {
        uint16_t raw = in[i];
        int32_t v = ((int32_t)raw - (int32_t)ADC_CONV_MID) * 16;
        out[i] = (int16_t)v;
        uint16_t mag = (uint16_t)(v < 0 ? -v : v); /* up to 32768 */
        if (mag > peak) {
            peak = mag;
        }
        if (raw <= ADC_CONV_CLIP_LO || raw >= ADC_CONV_CLIP_HI) {
            clipped++;
        }
    }
    l->clipped += clipped;
    l->peak = peak;
}

uint16_t adc_level_take_peak(adc_level_t *l)
{
    uint16_t p = l->peak;
    l->peak = 0;
    return p;
}
