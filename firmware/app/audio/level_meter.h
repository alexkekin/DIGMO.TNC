/*
 * Input level meter (HAL-free), Mobilinkd TNC3 format: min, max and mean of the raw 12-bit ADC
 * codes over windows of LEVEL_METER_BLOCKS blocks (100 ms). A completed window leaves
 * Vpp, Vavg, Vmin, Vmax in out as u16 big-endian, each code << 4 (Vpp = Vmax - Vmin).
 */
#ifndef LEVEL_METER_H
#define LEVEL_METER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define LEVEL_METER_BLOCKS 100u

typedef struct {
    uint16_t min, max;
    uint32_t sum, count;
    unsigned blocks;
    uint8_t out[8]; /* last completed window */
} level_meter_t;

void level_meter_init(level_meter_t *lm);

/* raw: ADC codes 0..4095; true when this block completed a window (out updated). */
bool level_meter_block(level_meter_t *lm, const uint16_t *raw, size_t n);

#endif /* LEVEL_METER_H */
