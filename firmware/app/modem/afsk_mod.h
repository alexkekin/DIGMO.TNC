/* AFSK 1200 (Bell 202) modulator: NRZI tone selection, continuous phase (HAL-free). */
#ifndef AFSK_MOD_H
#define AFSK_MOD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "afsk_sine.h"

typedef struct {
    float fs, baud, mark_hz, space_hz;
    float amplitude;  /* peak of the mark tone in int16 counts (<= 32767) */
    float space_gain; /* multiplier applied to space-tone samples */
} afsk_mod_cfg_t;

/* Default tone peak, int16 counts. */
#define AFSK_MOD_AMPLITUDE 16000.0f

#define AFSK_MOD_CFG_DEFAULT(fs_) \
    { (fs_), AFSK_BAUD, AFSK_MARK_HZ, AFSK_SPACE_HZ, AFSK_MOD_AMPLITUDE, 1.0f }

#define AFSK_MOD_CFG_300(fs_) \
    { (fs_), AFSK300_BAUD, AFSK300_MARK_HZ, AFSK300_SPACE_HZ, AFSK_MOD_AMPLITUDE, 1.0f }

typedef struct {
    const uint8_t *bits; /* packed LSB-first, must stay valid while busy */
    size_t nbits, idx;
    uint32_t phase, step_mark, step_space, step_bit, bit_acc;
    float amp_mark, amp_space;
    bool space, need_bit, active;
} afsk_mod_t;

void afsk_mod_init(afsk_mod_t *m, const afsk_mod_cfg_t *cfg);

/* Begin a stream of nbits data bits (before NRZI): a 0 toggles the tone, a 1 keeps
 * it. Starts on mark. Phase is continuous across tone changes. */
void afsk_mod_start(afsk_mod_t *m, const uint8_t *bits, size_t nbits);

/* Continue with a new segment of nbits after the previous one ended (afsk_mod_fill returned
 * < n). Keeps the tone (NRZI state), phase and bit clock: a stream split into segments is
 * sample-identical to the same bits started at once. */
void afsk_mod_continue(afsk_mod_t *m, const uint8_t *bits, size_t nbits);

/* Write up to n samples; returns the number written, which is < n once the stream
 * has ended (and 0 afterwards). */
size_t afsk_mod_fill(afsk_mod_t *m, int16_t *out, size_t n);

bool afsk_mod_busy(const afsk_mod_t *m);

#endif
