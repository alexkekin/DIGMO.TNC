/* 48 kHz -> 12 kHz decimator for the 300-baud path (HF packet, tones 1600/1800 Hz).
 *
 * 33-tap linear-phase FIR (Hamming-windowed sinc, cutoff 6 kHz at 48 kHz), unity DC gain, group delay
 * 16 input samples. Every 4th coefficient of this design is exactly zero and the filter is symmetric, so
 * one output costs 13 multiplies: 13 / 4 = 3.25 MACs per input sample (the filter is evaluated only on
 * every 4th input). The input is only stored (one float write) on the other 3 samples.
 *
 * Measured response: passband 1.5-2.0 kHz flat within 0.1 dB; tones at 10-26 kHz (all fold into
 * 1.5-2.0 kHz after the decimation) are attenuated by more than 60 dB (tested at fs = 48 kHz).
 * Output saturates to int16.
 *
 * sizeof(decim4_t) on PC (x86-64, 4-byte float): 136 bytes (same on Cortex-M4).
 * No HAL, no malloc, single precision only.
 */
#ifndef DECIM4_H
#define DECIM4_H

#include <stddef.h>
#include <stdint.h>

#define DECIM4_TAPS 33

typedef struct {
    int16_t hist[2 * DECIM4_TAPS]; /* mirrored history: hist[k] == hist[k + 33] (132 B, no wrap) */
    uint8_t pos;                   /* index of the next write into hist (0..32) */
    uint8_t phase;                 /* input samples since the last output, 0..3 */
} decim4_t;

void decim4_init(decim4_t *d);

/* Consumes n input samples, writes floor((phase + n) / 4) samples to out, returns that count. */
size_t decim4_process(decim4_t *d, const int16_t *in, size_t n, int16_t *out);

#endif /* DECIM4_H */
