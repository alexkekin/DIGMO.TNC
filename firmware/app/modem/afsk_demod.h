/* AFSK demodulator, variant A (HAL-free), configured per speed by afsk_demod_cfg_t:
 * first-order input high-pass, I/Q correlators against the mark/space tones over a
 * window of window_bits bit periods, per-tone AGC, then a slicer (tone decision, Dire
 * Wolf style DPLL, NRZI, DCD).
 *   1200 baud (1200/2200 Hz): 900 Hz high-pass (removes DC and the low end of
 *        de-emphasized speaker audio), one-bit window, decision on span-normalised
 *        (per-tone AGC) amplitudes.
 *   300 baud (1600/1800 Hz, optional reference offset): 30 Hz high-pass, 1.5-bit window,
 *        valley-subtracted decision (span_norm false).
 *
 * Several slicers (variant C) run over one set of correlators: each has its own mark/space
 * gain (twist), DPLL, DCD and bit callback context. Slicer k decides mark when
 * mark - space > (gain_k - 1) * (space - ref): ref = -0.5 for the span-normalised (centred)
 * amplitudes, 0 for the valley-subtracted ones, i.e. the gain scales the space amplitude
 * above its floor. Gain 1 is exactly the single-slicer decision mark > space.
 *
 * DCD deviates from the spec's per-transition history; see afsk_demod.c (step 9).
 *
 * sizeof(afsk_demod_t): see test_afsk_demod output; 960 bytes are the correlator rings. */
#ifndef AFSK_DEMOD_H
#define AFSK_DEMOD_H

#include <stdbool.h>
#include <stdint.h>

#include "afsk_sine.h"

/* Longest correlator window in samples: the 300-baud 1.5-bit window at 12 kHz (60); the
 * 1200 path uses 40 at 48 kHz. */
#define AFSK_DEMOD_MAX_WIN 60

/* Slicers per demodulator (variant C). */
#ifndef AFSK_DEMOD_MAX_SLICERS
#define AFSK_DEMOD_MAX_SLICERS 3
#endif

/* Receives one data bit (after NRZI decoding) per recovered bit clock. */
typedef void (*afsk_bit_cb)(void *ctx, int bit);

typedef struct {
    int32_t pll;      /* DPLL counter; a + -> - wrap is the bit sampling instant */
    int32_t pll_step; /* round(2^32 * baud / fs) */
    uint8_t prev_tone, last_tone; /* tone at previous sample / at previous bit sample */
    uint32_t good_hist; /* per bit: 1 if a transition fell near the expected edge */
    uint16_t bad_hist;  /* per bit: 1 if a transition fell away from it (16 bits kept,
                           readers mask the last 8 or 12) */
    uint8_t good_flag, bad_flag; /* transitions seen since the last bit sample */
    uint32_t score;     /* per bit: good - bad over the last 8 bits >= threshold (turn on) */
    uint32_t score_stay; /* same over the last 12 bits (keep on) */
    bool dcd;
    float gain;         /* space gain (twist), 1 = plain mark > space */
    float ref;          /* amplitude floor the gain is applied above */
    afsk_bit_cb cb;
    void *ctx;
} afsk_slicer_t;

typedef struct {
    float fs, baud, mark_hz, space_hz; /* reference tones; an offset demod just shifts both */
    float hpf_corner_hz;               /* input high-pass corner (1200: 900) */
    float window_bits;                 /* correlator window in bit periods (1200: 1.0) */
    bool span_norm;                    /* decision on per-tone AGC-normalised amplitudes (1200);
                                          false: valley-subtracted amplitudes, no span division (300) */
    uint8_t nslicers;                  /* 1..AFSK_DEMOD_MAX_SLICERS (0 is taken as 1) */
    float slicer_gain[AFSK_DEMOD_MAX_SLICERS]; /* per slicer; <= 0 is taken as 1 */
} afsk_demod_cfg_t;

#define AFSK_DEMOD_CFG_1200(fs_) \
    { (fs_), AFSK_BAUD, AFSK_MARK_HZ, AFSK_SPACE_HZ, 900.0f, 1.0f, true, 1u, { 1.0f } }

/* Tuned 300-baud config at fs (the 12 kHz decimated rate, or 11025 Hz at 44.1 kHz
 * input); reference tones 1600 + offset_hz and 1800 + offset_hz. See afsk_demod.c. */
afsk_demod_cfg_t afsk_demod_cfg_300(float fs, float offset_hz);

typedef struct {
    /* Hot scalar fields and slicers sit first (offsets 0..244) so every ARM Thumb-2 VLDR/VSTR
     * and ring[0..3] base offset (244..964) fits inside the 1020-byte immediate limit. */
    float hpf_x1, hpf_y1;                     /* input high-pass state */
    float hpf_pole;                           /* input high-pass pole, set from fs */
    uint32_t ph_mark, ph_space;               /* reference NCO phases */
    uint32_t step_mark, step_space;
    uint16_t win, idx;                        /* window length and ring index */
    float sum[4];
    float fresh[4];                           /* running sum over the current window */
    float m_peak, m_valley, s_peak, s_valley; /* per-tone AGC */
    float lvl_mark, lvl_space;                /* last tone amplitudes (correlator sums) */
    float scale_mark, scale_space;            /* sums -> input counts: 2 / (win * |H(tone)|) */
    bool span_norm;                           /* from cfg */
    uint8_t nslicers;
    afsk_slicer_t slicer[AFSK_DEMOD_MAX_SLICERS];
    float ring[4][AFSK_DEMOD_MAX_WIN];        /* mark I, mark Q, space I, space Q */
} afsk_demod_t;

/* Window = round(fs * window_bits / baud), clamped to [4, AFSK_DEMOD_MAX_WIN]. */
void afsk_demod_init(afsk_demod_t *d, const afsk_demod_cfg_t *cfg, afsk_bit_cb cb, void *ctx);

/* Back to the state right after afsk_demod_init with the same config, slicer contexts and
 * gains: clears the signal state, keeps what init derived from the config (no libm). */
void afsk_demod_reset(afsk_demod_t *d);

/* Process one input sample; may call the bit callback once. */
void afsk_demod_sample(afsk_demod_t *d, int16_t x);

/* Last mark/space tone amplitudes in input counts: corrected for the window and the input
 * high-pass at each tone, so a pure tone of amplitude A reads about A on its own tone. */
void afsk_demod_tone_levels(const afsk_demod_t *d, float *mark, float *space);

/* Any slicer has DCD. */
bool afsk_demod_dcd(const afsk_demod_t *d);

/* DCD of slicer k (false if k is out of range). */
bool afsk_demod_slicer_dcd(const afsk_demod_t *d, unsigned k);

/* Bit callback context of slicer k (all slicers start with the ctx given to init). */
void afsk_demod_set_slicer_ctx(afsk_demod_t *d, unsigned k, void *ctx);

/* Slicer: reset, and feed one pair of AGC-normalised tone amplitudes per sample. */
void afsk_slicer_init(afsk_slicer_t *s, float fs, float baud, afsk_bit_cb cb, void *ctx);
void afsk_slicer_update(afsk_slicer_t *s, float mark, float space);

/* Space gain and the floor it applies above (init: gain 1, ref 0). */
void afsk_slicer_set_gain(afsk_slicer_t *s, float gain, float ref);

#endif
