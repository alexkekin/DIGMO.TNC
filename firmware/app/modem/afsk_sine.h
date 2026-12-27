/* Shared AFSK constants and 256-entry sine table lookup (HAL-free). */
#ifndef AFSK_SINE_H
#define AFSK_SINE_H

#include <stdint.h>

#define AFSK_MARK_HZ 1200.0f
#define AFSK_SPACE_HZ 2200.0f
#define AFSK_BAUD 1200.0f

#define AFSK300_MARK_HZ 1600.0f
#define AFSK300_SPACE_HZ 1800.0f
#define AFSK300_BAUD 300.0f

extern const float afsk_sine_table[256]; /* sinf(2*pi*i/256) */

/* Phase is a 32-bit accumulator: 2^32 = one full cycle. */
static inline float afsk_sin(uint32_t phase) { return afsk_sine_table[phase >> 24]; }

static inline float afsk_cos(uint32_t phase)
{
    return afsk_sine_table[(uint8_t)((phase >> 24) + 64u)];
}

/* Phase increment per sample for a tone of hz at sample rate fs: round(hz/fs * 2^32).
 * Uses double; call at init time only. */
uint32_t afsk_phase_step(float hz, float fs);

#endif
