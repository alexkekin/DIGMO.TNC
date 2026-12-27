/*
 * Input twist meter (HAL-free) for POLL_INPUT_TWIST: mean power of the 1200 mark and space tone
 * levels over TWIST_METER_BLOCKS blocks (5 s), only while the 1200 DCD is on. Result, Mobilinkd
 * TNC3 format: mark and space as i16 big-endian, round(10 * log10(power / 32768^2) * 256), i.e.
 * dB relative to full scale in Q8; no DCD sample at all -> 0x8000 for both.
 */
#ifndef TWIST_METER_H
#define TWIST_METER_H

#include <stdbool.h>
#include <stdint.h>

#define TWIST_METER_BLOCKS 5000u

typedef struct {
    float blk_m, blk_s; /* sums of squares in the current block */
    uint32_t blk_n;
    double sum_m, sum_s;
    uint32_t n;
    uint32_t blocks;
} twist_meter_t;

void twist_meter_start(twist_meter_t *t);

/* One 1200 demod sample: tone levels in input counts and the 1200 DCD. */
void twist_meter_sample(twist_meter_t *t, float mark, float space, bool dcd);

/* End of a block; true after TWIST_METER_BLOCKS blocks, with the result in out. */
bool twist_meter_block(twist_meter_t *t, uint8_t out[4]);

#endif /* TWIST_METER_H */
