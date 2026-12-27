/*
 * Automatic input gain (HAL-free) for ADJUST_INPUT_LEVELS: measure the input for
 * AUTO_GAIN_MEASURE_BLOCKS blocks at the current PGA step, then pick the highest step whose
 * predicted peak (nominal gain ratios 1, 3, 7, 15, 31) stays below half of full scale. A clipped
 * measurement steps down one and measures again after AUTO_GAIN_SETTLE_BLOCKS (at most
 * AUTO_GAIN_ROUNDS rounds); a peak below 3 % of full scale (silence, squelch closed) keeps the step.
 */
#ifndef AUTO_GAIN_H
#define AUTO_GAIN_H

#include <stdbool.h>
#include <stdint.h>

#define AUTO_GAIN_STEPS          5u
#define AUTO_GAIN_MEASURE_BLOCKS 2000u
#define AUTO_GAIN_SETTLE_BLOCKS  50u
#define AUTO_GAIN_ROUNDS         5u
#define AUTO_GAIN_SILENT         983u   /* 3 % of 32768 */
#define AUTO_GAIN_TARGET         16384u /* half of full scale */

typedef struct {
    uint8_t step;
    unsigned rounds;
    uint32_t left;   /* blocks left in the current phase */
    bool settling;
    uint16_t peak;
    bool clipped;
    bool silent; /* the finished run kept the step: the input was silent */
} auto_gain_t;

void auto_gain_start(auto_gain_t *a, uint8_t step);

/* One block: its peak |sample| (int16 scale, 0..32768) and whether a sample clipped. Returns
 * true when done; *step is the step to apply now (it changes during the run after a clip). */
bool auto_gain_block(auto_gain_t *a, uint16_t peak, bool clipped, uint8_t *step);

#endif /* AUTO_GAIN_H */
