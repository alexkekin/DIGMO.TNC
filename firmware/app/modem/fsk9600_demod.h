/* G3RUH / K9NG 9600 baud baseband FSK demodulator (HAL-free, 48 kHz = 5 samples/bit).
 *
 * Chain: 15-tap symmetric matched LPF (fc = 6 kHz @ 48 kHz) -> adaptive DC/envelope tracker ->
 * sub-sample zero-crossing DPLL with linear eye interpolation -> 3 threshold-offset slicers ->
 * 17-bit self-synchronizing descrambler (1 + x^-12 + x^-17) -> NRZI decode -> bit callback.
 *
 * Polarity-invariant (inverting the analog waveform decodes identical bits).
 */
#ifndef FSK9600_DEMOD_H
#define FSK9600_DEMOD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define FSK9600_MAX_SLICERS 3u
#define FSK9600_LPF_TAPS    15u

typedef void (*fsk9600_bit_cb)(void *ctx, int bit);

typedef struct {
    uint32_t lfsr;     /* 17-bit self-synchronizing descrambler */
    uint8_t prev_desc; /* previous descrambled bit for NRZI */
    uint8_t hdlc_sr;   /* last 8 decoded bits for 0x7E flag detection */
    uint8_t flag_hits; /* recent consecutive/clustered flag score */
    uint16_t flag_age; /* bits since last 0x7E flag */
    bool dcd;          /* per-slicer carrier detect */
    void *ctx;
} fsk9600_slicer_t;

typedef struct {
    float lpf_buf[FSK9600_LPF_TAPS];
    uint8_t lpf_pos;
    float fs;
    float spb;      /* samples per bit (5.0f at 48 kHz) */
    float half_spb; /* spb * 0.5f */
    float prev_y;   /* previous matched-filter output */
    float env_hi;   /* adaptive upper peak tracker */
    float env_lo;   /* adaptive lower peak tracker */
    float mid;      /* (env_hi + env_lo) * 0.5f */
    float amp;      /* (env_hi - env_lo) * 0.5f */
    float phase;    /* DPLL phase in [0, spb) */
    float jitter;   /* EWMA of normalized crossing timing error in [0, 1] */
    uint16_t dcd_hang;
    uint16_t no_edge_cnt;
    bool sampled;   /* mid-bit already sampled in current symbol */
    bool dcd;       /* combined DCD */
    fsk9600_slicer_t slicer[FSK9600_MAX_SLICERS];
    fsk9600_bit_cb cb;
} fsk9600_demod_t;

void fsk9600_demod_init(fsk9600_demod_t *d, float fs, fsk9600_bit_cb cb, void *ctx0);

/* Set the callback context for slicer k (0..FSK9600_MAX_SLICERS-1). */
void fsk9600_demod_set_slicer_ctx(fsk9600_demod_t *d, unsigned k, void *ctx);

/* Reset signal state while preserving fs, callback and slicer contexts. */
void fsk9600_demod_reset(fsk9600_demod_t *d);

/* Process one 48 kHz signed 16-bit baseband sample. */
void fsk9600_demod_sample(fsk9600_demod_t *d, int16_t x);

/* Combined DCD (true if carrier is detected). */
bool fsk9600_demod_dcd(const fsk9600_demod_t *d);

/* Per-slicer DCD (used by modem_rx to gate bad-FCS noise frames). */
bool fsk9600_demod_slicer_dcd(const fsk9600_demod_t *d, unsigned k);

#endif /* FSK9600_DEMOD_H */
