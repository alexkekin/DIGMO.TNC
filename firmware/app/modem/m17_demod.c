/* M17 Packet Mode 4FSK baseband demodulator (48 kHz, 10 sps). */
#include "m17_demod.h"

#include <math.h>
#include <string.h>

enum {
    ST_SEARCH_LSF = 0,
    ST_COLLECT_LSF,
    ST_SEARCH_PKT,
    ST_COLLECT_PKT
};

#define M17_SYNC_R2_LSF   0.86f
#define M17_SYNC_R2_PKT   0.72f
#define M17_SYNC_MIN_AMP  35.0f   /* min |a| (unit symbol amplitude -> +-3 is >= 105 counts) */
#define M17_PKT_TIMEOUT_S 4320u   /* 90 ms @ 48 kHz without a valid PKT syncword */

/* Half of 81-tap symmetric RRC matched filter (alpha=0.5, span=8, sps=10), scaled by
 * (1 / sqrt(10)) * 32768 (Q15) for unity DC gain and exact matched response with m17_mod. */
static const int16_t m17_rrc_rx_q15[M17_RRC_HALF] = {
    -33,  -30,  -20,   -4,   16,   35,   49,   55,   50,   34,
     10,  -18,  -44,  -61,  -64,  -49,  -18,   26,   75,  116,
    139,  132,   88,    5, -111, -246, -378, -482, -528, -491,
   -348,  -88,  287,  763, 1313, 1896, 2467, 2976, 3378, 3636,
   3725
};

static void set_dcd(m17_demod_t *d, bool on)
{
    if (d->dcd != on) {
        d->dcd = on;
        if (d->dcd_cb != NULL) {
            d->dcd_cb(d->cb_ctx, on);
        }
    }
}

void m17_demod_init(m17_demod_t *d, m17_frame_cb_t frame_cb, m17_dcd_cb_t dcd_cb, void *ctx)
{
    uint8_t can = d->can;
    memset(d, 0, sizeof *d);
    d->frame_cb = frame_cb;
    d->dcd_cb = dcd_cb;
    d->cb_ctx = ctx;
    d->can = can & 0x0Fu;
    d->state = ST_SEARCH_LSF;
}

void m17_demod_set_can(m17_demod_t *d, uint8_t can)
{
    d->can = can & 0x0Fu;
}

bool m17_demod_dcd(const m17_demod_t *d)
{
    return d->dcd;
}

/* 81-tap symmetric FIR (41 multiplies per sample). */
static int16_t fir_push(m17_demod_t *d, int16_t x)
{
    d->fir_buf[d->fir_pos] = x;
    /* Index of oldest sample (0..80): oldest is (fir_pos + 1) mod 81, newest is fir_pos. */
    unsigned hi = d->fir_pos;
    unsigned lo = (hi + 1u < M17_RRC_TAPS) ? (hi + 1u) : 0u;
    int32_t acc = 0;
    for (unsigned k = 0; k < M17_RRC_HALF - 1u; k++) {
        acc += (int32_t)((int32_t)d->fir_buf[lo] + (int32_t)d->fir_buf[hi]) *
               (int32_t)m17_rrc_rx_q15[k];
        if (++lo == M17_RRC_TAPS) {
            lo = 0u;
        }
        hi = (hi == 0u) ? (M17_RRC_TAPS - 1u) : (hi - 1u);
    }
    acc += (int32_t)d->fir_buf[lo] * (int32_t)m17_rrc_rx_q15[M17_RRC_HALF - 1u];
    if (++d->fir_pos == M17_RRC_TAPS) {
        d->fir_pos = 0u;
    }
    int32_t y = (acc + 16384) >> 15;
    if (y > 32767) {
        y = 32767;
    } else if (y < -32768) {
        y = -32768;
    }
    return (int16_t)y;
}

/* Closed-form least-squares fit y[k] ~= a * swd[k] + b over 8 symbols spaced by 10 samples.
 * Both SYNC_LSF (sum=+6) and SYNC_PKT (sum=-6) have centered sum-of-squares S_ss = 67.5. */
static float sync_fit(const m17_demod_t *d, const int8_t swd[M17_SYM_SWD], float swd_mean,
                      float *out_a, float *out_b)
{
    float y[M17_SYM_SWD];
    float sum_y = 0.0f;
    float sum_sy = 0.0f;
    /* sync_pos points to the slot just written (newest sample = symbol 7); symbol k is
     * (7 - k) * 10 samples earlier. */
    unsigned base = d->sync_pos;
    for (int k = (int)M17_SYM_SWD - 1; k >= 0; k--) {
        float v = (float)d->sync_buf[base];
        y[k] = v;
        sum_y += v;
        sum_sy += (float)swd[k] * v;
        base = (base >= M17_SPS) ? (base - M17_SPS) : (base + M17_SYNC_RING - M17_SPS);
    }
    float mean_y = sum_y * 0.125f;
    float s_sy = sum_sy - swd_mean * sum_y;
    float s_yy = 0.0f;
    for (unsigned k = 0; k < M17_SYM_SWD; k++) {
        float dy = y[k] - mean_y;
        s_yy += dy * dy;
    }
    if (s_yy < 1.0f) {
        *out_a = 0.0f;
        *out_b = mean_y;
        return 0.0f;
    }
    float a = s_sy * (1.0f / 67.5f);
    *out_a = a;
    *out_b = mean_y - a * swd_mean;
    return (s_sy * s_sy) / (67.5f * s_yy);
}

static uint8_t clamp_soft(float v)
{
    if (v <= 0.0f) {
        return 0u;
    }
    if (v >= (float)M17_SOFT_MAX) {
        return M17_SOFT_MAX;
    }
    return (uint8_t)(v + 0.5f);
}

/* Slice a normalized 4FSK symbol z ~= {-3,-1,+1,+3} into two soft bits (0..254). */
static void slice_symbol(float z, uint8_t *s1, uint8_t *s0)
{
    /* MSB (sign): +3/+1 -> 0, -1/-3 -> 1 */
    *s1 = clamp_soft(127.0f - z * 63.5f);
    /* LSB (magnitude): +-1 -> 0, +-3 -> 1 */
    float az = fabsf(z);
    *s0 = clamp_soft((az - 1.0f) * 127.0f);
}

static void abort_packet(m17_demod_t *d, bool report_bad)
{
    if (report_bad && d->lsf_valid && d->frame_cb != NULL) {
        d->frame_cb(d->cb_ctx, NULL, 0u, false);
    }
    d->lsf_valid = false;
    d->pkt_len = 0u;
    d->expect_fn = 0u;
    d->state = ST_SEARCH_LSF;
    d->peak_armed = false;
    set_dcd(d, false);
}

static void handle_viterbi_done(m17_demod_t *d)
{
    if (d->vit.is_lsf) {
        m17_lsf_t lsf;
        (void)m17_viterbi_finish_lsf(&d->vit, &lsf);
        if (m17_lsf_crc_ok(&lsf) && m17_lsf_is_packet(&lsf) && m17_lsf_can(&lsf) == d->can) {
            d->lsf = lsf;
            d->lsf_valid = true;
            d->pkt_len = 0u;
            d->expect_fn = 0u;
            set_dcd(d, true);
        } else {
            /* Invalid LSF CRC, stream frame, or CAN mismatch: return to LSF search. */
            abort_packet(d, false);
        }
        return;
    }

    /* Packet frame finished decoding. */
    uint8_t chunk[M17_PKT_CHUNK];
    bool eof = false;
    uint8_t fn = 0u;
    (void)m17_viterbi_finish_pkt(&d->vit, chunk, &eof, &fn);

    if (!d->lsf_valid) {
        return;
    }
    if (eof) {
        if (fn == 0u || fn > M17_PKT_CHUNK ||
            (size_t)d->pkt_len + (size_t)fn > M17_PKT_MAX_BYTES) {
            abort_packet(d, true);
            return;
        }
        memcpy(&d->pkt_buf[d->pkt_len], chunk, fn);
        d->pkt_len = (uint16_t)(d->pkt_len + fn);

        uint8_t ax25[M17_AX25_MAX_LEN];
        bool crc_ok = false;
        size_t ax_len = m17_bridge_decode(&d->lsf, d->pkt_buf, d->pkt_len, ax25, sizeof ax25,
                                          &crc_ok);
        d->lsf_valid = false;
        d->pkt_len = 0u;
        d->expect_fn = 0u;
        d->state = ST_SEARCH_LSF;
        d->peak_armed = false;
        set_dcd(d, false);

        if (d->frame_cb != NULL) {
            if (ax_len > 0u) {
                d->frame_cb(d->cb_ctx, ax25, ax_len, true);
            } else if (!crc_ok) {
                d->frame_cb(d->cb_ctx, NULL, 0u, false);
            }
        }
    } else {
        if (fn != d->expect_fn || (size_t)d->pkt_len + M17_PKT_CHUNK > M17_PKT_MAX_BYTES) {
            abort_packet(d, true);
            return;
        }
        memcpy(&d->pkt_buf[d->pkt_len], chunk, M17_PKT_CHUNK);
        d->pkt_len = (uint16_t)(d->pkt_len + M17_PKT_CHUNK);
        d->expect_fn++;
    }
}

/* Check for syncword peak; when locked, transitions to COLLECT_* and returns true. */
static void step_sync_search(m17_demod_t *d, bool for_lsf)
{
    const int8_t *swd = for_lsf ? m17_sync_lsf_syms : m17_sync_pkt_syms;
    const float swd_mean = for_lsf ? 0.75f : -0.75f;
    const float r2_thr = for_lsf ? M17_SYNC_R2_LSF : M17_SYNC_R2_PKT;

    float a = 0.0f, b = 0.0f;
    float r2 = sync_fit(d, swd, swd_mean, &a, &b);

    bool pol_ok = for_lsf || (a * d->lsf_gain_a > 0.0f);
    if (pol_ok && r2 >= r2_thr && fabsf(a) >= M17_SYNC_MIN_AMP) {
        if (!d->peak_armed || r2 > d->peak_r2) {
            d->peak_armed = true;
            d->peak_age = 0u;
            d->peak_r2 = r2;
            d->peak_a = a;
            d->peak_b = b;
        } else {
            d->peak_age++;
        }
    } else if (d->peak_armed) {
        d->peak_age++;
    }

    if (d->peak_armed && d->peak_age >= 2u) {
        d->gain_a = d->peak_a;
        if (for_lsf) {
            d->lsf_gain_a = d->peak_a;
            d->lsf_r2 = d->peak_r2;
        }
        d->dc_b = d->peak_b;
        /* Peak occurred peak_age samples ago; first payload symbol is 10 samples after peak. */
        d->sps_cnt = (uint8_t)(M17_SPS - d->peak_age);
        d->sym_idx = 0u;
        d->peak_armed = false;
        d->state = for_lsf ? ST_COLLECT_LSF : ST_COLLECT_PKT;
        d->pkt_wait = 0u;
    }
}

static void process_chunk(m17_demod_t *d, const int16_t *in, size_t n)
{
    /* Run incremental Viterbi slice (32 steps/ms -> 8 ms per frame, 32 ms ahead of next frame). */
    if (d->vit.active) {
        if (m17_viterbi_step(&d->vit, M17_VIT_STEPS_MS)) {
            handle_viterbi_done(d);
        }
    }

    for (size_t i = 0; i < n; i++) {
        int16_t y = fir_push(d, in[i]);
        if (++d->sync_pos == M17_SYNC_RING) {
            d->sync_pos = 0u;
        }
        d->sync_buf[d->sync_pos] = y;

        switch (d->state) {
        case ST_SEARCH_LSF:
            step_sync_search(d, true);
            break;

        case ST_COLLECT_LSF:
            /* Allow a significantly stronger real LSF syncword to preempt a false noise lock. */
            if (d->sym_idx > 2u) {
                float a = 0.0f, b = 0.0f;
                float r2 = sync_fit(d, m17_sync_lsf_syms, 0.75f, &a, &b);
                if (r2 >= M17_SYNC_R2_LSF && fabsf(a) >= M17_SYNC_MIN_AMP &&
                    (fabsf(a) > 1.4f * fabsf(d->lsf_gain_a) || r2 > d->lsf_r2 + 0.03f)) {
                    d->peak_armed = true;
                    d->peak_age = 0u;
                    d->peak_r2 = r2;
                    d->peak_a = a;
                    d->peak_b = b;
                    d->state = ST_SEARCH_LSF;
                    break;
                }
            }
            /* fallthrough */
        case ST_COLLECT_PKT:
            if (--d->sps_cnt == 0u) {
                d->sps_cnt = M17_SPS;
                float z = ((float)y - d->dc_b) / d->gain_a;
                slice_symbol(z, &d->soft_cur[2u * d->sym_idx], &d->soft_cur[2u * d->sym_idx + 1u]);
                d->sym_idx++;
                if (d->sym_idx == M17_SYM_PLD) {
                    /* Finish any straggler Viterbi before starting the new frame. */
                    if (d->vit.active) {
                        (void)m17_viterbi_step(&d->vit, M17_LSF_STEPS);
                        handle_viterbi_done(d);
                    }
                    bool was_lsf = (d->state == ST_COLLECT_LSF);
                    m17_viterbi_start(&d->vit, d->soft_cur, was_lsf);
                    /* Always look for PKT next (if LSF fails CRC in 8 ms, handle_viterbi_done
                     * resets state back to ST_SEARCH_LSF well before any false PKT completes). */
                    d->state = ST_SEARCH_PKT;
                    d->peak_armed = false;
                    d->pkt_wait = 0u;
                }
            }
            break;

        case ST_SEARCH_PKT:
            /* While LSF CRC is not yet verified, still allow a stronger real LSF syncword
             * to preempt a false noise lock. */
            if (!d->lsf_valid) {
                float a = 0.0f, b = 0.0f;
                float r2 = sync_fit(d, m17_sync_lsf_syms, 0.75f, &a, &b);
                if (r2 >= M17_SYNC_R2_LSF && fabsf(a) >= M17_SYNC_MIN_AMP &&
                    (fabsf(a) > 1.4f * fabsf(d->lsf_gain_a) || r2 > d->lsf_r2 + 0.03f)) {
                    d->vit.active = false;
                    d->peak_armed = true;
                    d->peak_age = 0u;
                    d->peak_r2 = r2;
                    d->peak_a = a;
                    d->peak_b = b;
                    d->state = ST_SEARCH_LSF;
                    break;
                }
            }
            /* SYNC_PKT arrives exactly 80 samples (8 symbols) after the previous frame's last
             * payload symbol; gating search to pkt_wait >= 68 prevents false sidelobe locks on
             * the tail of the previous frame. */
            if (d->pkt_wait >= 68u) {
                step_sync_search(d, false);
            }
            if (d->state == ST_SEARCH_PKT) {
                d->pkt_wait++;
                if (d->pkt_wait >= M17_PKT_TIMEOUT_S) {
                    abort_packet(d, true);
                }
            }
            break;

        default:
            d->state = ST_SEARCH_LSF;
            break;
        }
    }
}

void m17_demod_process(m17_demod_t *d, const int16_t *in, size_t n)
{
    for (size_t off = 0; off < n;) {
        size_t chunk = (n - off > 48u) ? 48u : (n - off);
        process_chunk(d, in + off, chunk);
        off += chunk;
    }
}
