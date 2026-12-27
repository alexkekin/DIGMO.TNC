#include "fsk9600_demod.h"

#include <math.h>
#include <string.h>

/* 15-tap symmetric Hamming-windowed sinc LPF, fc = 6000 Hz at fs = 48000 Hz.
 * h[k] == h[14 - k], h[3] == 0 -> only 7 multiplies per sample. */
static const float g_lpf_h[8] = {
    -0.0025776f,
    -0.0066745f,
    -0.0114211f,
    +0.0000000f,
    +0.0482925f,
    +0.1318594f,
    +0.2152654f,
    +0.2505116f,
};

/* Three slicer threshold offsets as a fraction of half-amplitude `amp`. */
static const float g_slicer_off[FSK9600_MAX_SLICERS] = { 0.0f, -0.18f, +0.18f };

/* Envelope tracker constants (at 48 kHz: attack ~2.5 symbols, decay ~50 symbols). */
#define ENV_ATTACK 0.08f
#define ENV_DECAY  0.004f

/* DPLL loop gain: fast acquisition on TXDELAY flags, tight inertia while locked. */
#define PLL_GAIN_UNLOCK 0.25f
#define PLL_GAIN_LOCK   0.10f

/* DCD thresholds (amp in int16 counts; jitter in [0, 1], white noise mean = 0.50). */
#define FSK9600_MIN_AMP   120.0f
#define JITTER_ALPHA      0.045f
#define JITTER_ON         0.24f
#define JITTER_OFF        0.34f
#define JITTER_FLAG_MAX   0.36f
#define DCD_HANG_SAMPLES  400u /* ~80 symbols (~8.3 ms) */
#define NO_EDGE_MAX       160u /* ~32 symbols with no transition drops DCD */
#define FLAG_AGE_MAX      24u  /* bits */

static void clear_signal_state(fsk9600_demod_t *d)
{
    memset(d->lpf_buf, 0, sizeof d->lpf_buf);
    d->lpf_pos = 0u;
    d->prev_y = 0.0f;
    d->env_hi = 0.0f;
    d->env_lo = 0.0f;
    d->mid = 0.0f;
    d->amp = 0.0f;
    d->phase = 0.0f;
    d->jitter = 0.50f;
    d->dcd_hang = 0u;
    d->no_edge_cnt = NO_EDGE_MAX;
    d->sampled = false;
    d->dcd = false;
    for (unsigned k = 0u; k < FSK9600_MAX_SLICERS; k++) {
        void *saved_ctx = d->slicer[k].ctx;
        memset(&d->slicer[k], 0, sizeof d->slicer[k]);
        d->slicer[k].flag_age = FLAG_AGE_MAX;
        d->slicer[k].ctx = saved_ctx;
    }
}

void fsk9600_demod_init(fsk9600_demod_t *d, float fs, fsk9600_bit_cb cb, void *ctx0)
{
    memset(d, 0, sizeof *d);
    d->fs = fs;
    d->spb = fs / 9600.0f;
    d->half_spb = d->spb * 0.5f;
    d->cb = cb;
    for (unsigned k = 0u; k < FSK9600_MAX_SLICERS; k++) {
        d->slicer[k].ctx = ctx0;
    }
    clear_signal_state(d);
}

void fsk9600_demod_set_slicer_ctx(fsk9600_demod_t *d, unsigned k, void *ctx)
{
    if (k < FSK9600_MAX_SLICERS) {
        d->slicer[k].ctx = ctx;
    }
}

void fsk9600_demod_reset(fsk9600_demod_t *d)
{
    clear_signal_state(d);
}

static float lpf_push(fsk9600_demod_t *d, float x)
{
    uint8_t pos = d->lpf_pos;
    d->lpf_buf[pos] = x;

    /* Index helper modulo 15 without division. */
    uint8_t i_new = pos;
    uint8_t i_old = (pos + 1u == FSK9600_LPF_TAPS) ? 0u : (uint8_t)(pos + 1u);

    float acc = 0.0f;
    for (unsigned k = 0u; k < 7u; k++) {
        if (k != 3u) { /* g_lpf_h[3] == 0.0f */
            acc += g_lpf_h[k] * (d->lpf_buf[i_new] + d->lpf_buf[i_old]);
        }
        i_new = (i_new == 0u) ? (uint8_t)(FSK9600_LPF_TAPS - 1u) : (uint8_t)(i_new - 1u);
        i_old = (i_old + 1u == FSK9600_LPF_TAPS) ? 0u : (uint8_t)(i_old + 1u);
    }
    /* Center tap (k == 7): i_new == i_old. */
    acc += g_lpf_h[7] * d->lpf_buf[i_new];

    d->lpf_pos = (pos + 1u == FSK9600_LPF_TAPS) ? 0u : (uint8_t)(pos + 1u);
    return acc;
}

static void slicer_emit(fsk9600_demod_t *d, float y_eye)
{
    bool any_flag_dcd = false;
    bool low_jitter = (d->amp >= FSK9600_MIN_AMP) && (d->jitter < JITTER_ON);
    bool flag_ok = (d->amp >= FSK9600_MIN_AMP) && (d->jitter < JITTER_FLAG_MAX);

    for (unsigned k = 0u; k < FSK9600_MAX_SLICERS; k++) {
        fsk9600_slicer_t *s = &d->slicer[k];
        float thr = d->mid + g_slicer_off[k] * d->amp;
        uint32_t raw = (y_eye >= thr) ? 1u : 0u;

        /* 17-bit self-synchronizing G3RUH descrambler (1 + x^-12 + x^-17). */
        uint32_t desc = raw ^ ((s->lfsr >> 11) & 1u) ^ ((s->lfsr >> 16) & 1u);
        s->lfsr = ((s->lfsr << 1) | raw) & 0x1FFFFu;

        /* NRZI decode: same -> 1, toggle -> 0 (polarity-invariant). */
        int bit = (desc == s->prev_desc) ? 1 : 0;
        s->prev_desc = (uint8_t)desc;

        /* Track HDLC flag 0x7E (01111110, LSB-first). */
        s->hdlc_sr = (uint8_t)((s->hdlc_sr >> 1) | ((uint8_t)bit << 7));
        if (s->hdlc_sr == 0x7Eu) {
            if (s->flag_age <= 10u && s->flag_hits < 8u) {
                s->flag_hits++;
            } else if (s->flag_hits == 0u) {
                s->flag_hits = 1u;
            }
            s->flag_age = 0u;
        } else if (s->flag_age < FLAG_AGE_MAX) {
            s->flag_age++;
            if (s->flag_age == FLAG_AGE_MAX) {
                s->flag_hits = 0u;
            }
        }

        if (flag_ok && s->flag_hits >= 2u) {
            any_flag_dcd = true;
        }
        s->dcd = d->dcd || low_jitter || (flag_ok && s->flag_hits >= 2u);

        if (d->cb != NULL) {
            d->cb(s->ctx, bit);
        }
    }

    if (any_flag_dcd) {
        d->dcd = true;
        d->dcd_hang = DCD_HANG_SAMPLES;
    }
}

void fsk9600_demod_sample(fsk9600_demod_t *d, int16_t x)
{
    float y = lpf_push(d, (float)x);

    /* Adaptive peak envelope tracker (tracks baseline wander and level changes). */
    if (y > d->env_hi) {
        d->env_hi += ENV_ATTACK * (y - d->env_hi);
    } else {
        d->env_hi += ENV_DECAY * (d->mid - d->env_hi);
    }
    if (y < d->env_lo) {
        d->env_lo += ENV_ATTACK * (y - d->env_lo);
    } else {
        d->env_lo += ENV_DECAY * (d->mid - d->env_lo);
    }
    d->mid = 0.5f * (d->env_hi + d->env_lo);
    d->amp = 0.5f * (d->env_hi - d->env_lo);

    float p0 = d->phase;
    float p1 = p0 + 1.0f;

    /* 1. Mid-bit eye sampling with linear interpolation before DPLL phase adjustment. */
    if (!d->sampled && p1 >= d->half_spb) {
        float t = d->half_spb - p0;
        if (t < 0.0f) {
            t = 0.0f;
        } else if (t > 1.0f) {
            t = 1.0f;
        }
        float y_eye = d->prev_y + t * (y - d->prev_y);
        d->sampled = true;
        slicer_emit(d, y_eye);
    }

    /* 2. Sub-sample zero-crossing DPLL. */
    float c0 = d->prev_y - d->mid;
    float c1 = y - d->mid;
    bool crossed = (c0 < 0.0f && c1 >= 0.0f) || (c0 >= 0.0f && c1 < 0.0f);
    if (crossed && d->amp >= FSK9600_MIN_AMP * 0.5f) {
        float denom = c0 - c1;
        float frac = (fabsf(denom) > 1e-6f) ? (c0 / denom) : 0.5f;
        if (frac < 0.0f) {
            frac = 0.0f;
        } else if (frac > 1.0f) {
            frac = 1.0f;
        }
        float cross_p = p0 + frac;
        if (cross_p >= d->spb) {
            cross_p -= d->spb;
        }
        float err = (cross_p >= d->half_spb) ? (cross_p - d->spb) : cross_p;

        float k_pll = d->dcd ? PLL_GAIN_LOCK : PLL_GAIN_UNLOCK;
        p1 -= k_pll * err;

        float norm_err = fabsf(err) / d->half_spb;
        d->jitter += JITTER_ALPHA * (norm_err - d->jitter);
        d->no_edge_cnt = 0u;
    } else if (d->no_edge_cnt < NO_EDGE_MAX) {
        d->no_edge_cnt++;
    }

    /* 3. Wrap phase cleanly into [0, spb). */
    if (p1 >= d->spb) {
        p1 -= d->spb;
        d->sampled = false;
    } else if (p1 < 0.0f) {
        p1 += d->spb;
        d->sampled = true;
    }
    d->phase = p1;
    d->prev_y = y;

    /* 4. Update DCD state with hysteresis and hang timer. */
    bool active_edges = (d->no_edge_cnt < NO_EDGE_MAX);
    if (d->amp >= FSK9600_MIN_AMP && active_edges && d->jitter < JITTER_ON) {
        d->dcd = true;
        d->dcd_hang = DCD_HANG_SAMPLES;
    } else if (d->dcd) {
        if (d->amp < FSK9600_MIN_AMP * 0.5f || !active_edges || d->jitter > JITTER_OFF) {
            if (d->dcd_hang > 0u) {
                d->dcd_hang--;
            }
            if (d->dcd_hang == 0u) {
                d->dcd = false;
                for (unsigned k = 0u; k < FSK9600_MAX_SLICERS; k++) {
                    d->slicer[k].dcd = false;
                }
            }
        } else {
            d->dcd_hang = DCD_HANG_SAMPLES;
        }
    }
}

bool fsk9600_demod_dcd(const fsk9600_demod_t *d)
{
    return d->dcd;
}

bool fsk9600_demod_slicer_dcd(const fsk9600_demod_t *d, unsigned k)
{
    return k < FSK9600_MAX_SLICERS ? d->slicer[k].dcd : false;
}
