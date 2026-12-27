/*
 * ADC block conversion (no HAL): 12-bit unsigned ADC samples around the 1.65 V bias become
 * full-scale int16 for the modem. Tracks clipping (samples at the rails) and the input peak,
 * so the radio's volume can be set by watching the counters in a debugger.
 */
#ifndef ADC_CONV_H
#define ADC_CONV_H

#include <stddef.h>
#include <stdint.h>

#define ADC_CONV_MID     2048u
#define ADC_CONV_CLIP_LO 8u    /* raw <= LO counts as clipped */
#define ADC_CONV_CLIP_HI 4087u /* raw >= HI counts as clipped */

typedef struct {
    uint32_t clipped; /* cumulative clipped samples (wraps) */
    uint16_t peak;    /* max |out| since the last adc_level_take_peak */
} adc_level_t;

void adc_level_init(adc_level_t *l);

/* out[i] = (in[i] - 2048) * 16; updates the clipping count and the peak. */
void adc_conv_block(const uint16_t *in, int16_t *out, size_t n, adc_level_t *l);

/* Peak since the last call; resets it to 0. */
uint16_t adc_level_take_peak(adc_level_t *l);

#endif /* ADC_CONV_H */
