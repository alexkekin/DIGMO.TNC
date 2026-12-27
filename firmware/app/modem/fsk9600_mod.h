/* G3RUH / K9NG 9600 baud baseband FSK modulator (HAL-free, 48 kHz = 5 samples/bit).
 *
 * Chain: HDLC bits (LSB-first) -> NRZI (0 toggles, 1 holds) -> 17-bit LFSR scrambler
 * (1 + x^-12 + x^-17) -> 5-symbol Gaussian BT=0.5 baseband shaping FIR (precomputed
 * 32x5 LUT, peak +-16000 counts scaled by output gain).
 */
#ifndef FSK9600_MOD_H
#define FSK9600_MOD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define FSK9600_BAUD      9600u
#define FSK9600_FS        48000u
#define FSK9600_SPB       5u /* 48000 / 9600 exact */
#define FSK9600_AMPLITUDE 16000.0f

typedef struct {
    const uint8_t *bits; /* packed LSB-first, must stay valid while busy */
    size_t nbits, idx;
    uint32_t lfsr;     /* 17-bit G3RUH scrambler shift register */
    int32_t gain_q15;  /* 0..32768 (32768 = unity -> +-16000 peak) */
    uint8_t nrzi;      /* 0 or 1 */
    uint8_t hist;      /* 5-symbol window (bit 0 = newest, bit 4 = oldest) */
    uint8_t sub;       /* phase within current symbol: 0..FSK9600_SPB-1 */
    bool scramble;     /* true = normal G3RUH, false = bypass (4800 Hz ALT test tone) */
    bool active;
} fsk9600_mod_t;

/* Initialize for 48 kHz, full gain (32768 = +-16000 peak), scrambler enabled. */
void fsk9600_mod_init(fsk9600_mod_t *m);

/* Set peak output scale in int16 counts (0..32767; 16000 = full nominal scale). */
void fsk9600_mod_set_amplitude(fsk9600_mod_t *m, float amplitude);

/* Enable/disable the 17-bit G3RUH scrambler (false used only for ALT 4800 Hz calibration tone). */
void fsk9600_mod_set_scramble(fsk9600_mod_t *m, bool on);

/* Begin a new transmission (resets NRZI, scrambler, symbol history and sub-sample phase). */
void fsk9600_mod_start(fsk9600_mod_t *m, const uint8_t *bits, size_t nbits);

/* Continue with the next bit segment after fsk9600_mod_fill() returned < n, preserving NRZI,
 * scrambler state and symbol history seamlessly across segments. */
void fsk9600_mod_continue(fsk9600_mod_t *m, const uint8_t *bits, size_t nbits);

/* Produce up to n samples; returns < n once the current segment has finished (0 afterwards). */
size_t fsk9600_mod_fill(fsk9600_mod_t *m, int16_t *out, size_t n);

bool fsk9600_mod_busy(const fsk9600_mod_t *m);

#endif /* FSK9600_MOD_H */
