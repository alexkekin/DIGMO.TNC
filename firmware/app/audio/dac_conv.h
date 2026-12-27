/* int16 audio -> 12-bit DAC codes (no HAL): full int16 scale maps onto 0..4095, 0 -> mid-scale. */
#ifndef DAC_CONV_H
#define DAC_CONV_H

#include <stddef.h>
#include <stdint.h>

#define DAC_CONV_MID 2048u

/* out[i] = (in[i] + 32768) >> 4: replaces the design's 2048 + in/16 (floor instead of
 * truncation, at most 1 LSB apart) and needs no clamp. */
void dac_conv_block(const int16_t *in, uint16_t *out, size_t n);

#endif /* DAC_CONV_H */
