#include "modem_rx.h"

#include "afsk_sine.h"

#include <math.h>
#include <string.h>

/* Worst-case tuning error the 300-baud path must cover (spec: +-50 Hz). */
#define TUNE_MAX_HZ 50.0f

/* Duplicate entries and per-demod good-frame marks are expired by a sweep every
 * EXPIRE_PERIOD input samples, so the wrapping 32-bit sample counter never makes a stale
 * entry look recent. The period must exceed the longest window (a maximum-length frame
 * at 300 baud: 342 * 8 * 192 samples at 57.6 kHz, about 0.53 M). */
#define EXPIRE_PERIOD (1u << 20)

_Static_assert(MODEM_RX_1200_N >= 1 && MODEM_RX_1200_N <= AFSK_DEMOD_MAX_SLICERS,
               "MODEM_RX_1200_N must fit the slicers of one demod");
_Static_assert(MODEM_RX_MAX_CHAN <= 8, "pending_mask holds one bit per channel");

/* Bad 1200 frames reported within this many bits of each other are copies from different
 * slicers (two real frames cannot close that close: a frame is at least 17 bytes). */
#define BAD_COPY_BITS 8u

static uint8_t chan_bit(const modem_rx_t *rx, const modem_rx_chan_t *ch)
{
    return (uint8_t)(1u << (unsigned)(ch - rx->ch));
}

static void on_fx25_hdlc_frame(void *ctx, const uint8_t *frame, size_t len, bool fcs_ok);
static void on_fx25_cw(void *ctx, const uint8_t *data, size_t k, int err_bytes);

static void on_bit(void *ctx, int bit)
{
    modem_rx_chan_t *ch = ctx;
    hdlc_rx_bit(&ch->hdlc, bit);
    fx25_rx_bit(&ch->fx25, bit, &ch->rx->rs_scratch);
}

static void report(modem_rx_t *rx, modem_speed_t speed, const uint8_t *frame, size_t len,
                   bool ok)
{
    if (rx->cb.frame != NULL) {
        rx->cb.frame(rx->cb.ctx, speed, frame, len, ok);
    }
}

/* Minimal air time of a len-byte frame plus FCS at the active speed, in input samples. */
static uint32_t frame_window(const modem_rx_t *rx, size_t len)
{
    return (uint32_t)(len + 2u) * 8u * rx->bit_len;
}

/* A good frame closed within the last bit on another active channel. Any length: two frames on
 * one channel cannot close less than a flag apart, and a neighbour that slipped a bit can see
 * the same frame a byte longer or shorter. */
static bool good_twin(const modem_rx_t *rx, const modem_rx_chan_t *self)
{
    for (int k = 0; k < (int)rx->nchan; k++) {
        const modem_rx_chan_t *o = &rx->ch[k];
        if (o != self && o->good_len != 0 && rx->t - o->good_t <= rx->bit_len) {
            return true;
        }
    }
    return false;
}

/* True if an equal frame was reported recently (the caller counts it); otherwise the
 * frame is remembered. */
static bool seen_recently_win(modem_rx_t *rx, size_t len, uint16_t fcs, uint32_t win)
{
    for (int i = 0; i < MODEM_RX_RECENT; i++) {
        const modem_rx_recent_t *e = &rx->recent[i];
        if (e->len == len && e->fcs == fcs && rx->t - e->t <= win) {
            return true;
        }
    }
    modem_rx_recent_t *e = &rx->recent[rx->recent_next];
    rx->recent_next = (uint8_t)((rx->recent_next + 1u) % MODEM_RX_RECENT);
    e->t = rx->t;
    e->len = (uint16_t)len;
    e->fcs = fcs;
    return false;
}

static bool seen_recently(modem_rx_t *rx, size_t len, uint16_t fcs)
{
    return seen_recently_win(rx, len, fcs, frame_window(rx, len));
}

static void on_hdlc_frame(void *ctx, const uint8_t *frame, size_t len, bool fcs_ok)
{
    modem_rx_chan_t *ch = ctx;
    modem_rx_t *rx = ch->rx;
    modem_speed_t speed = (modem_speed_t)ch->speed;

    if (!fcs_ok) {
        bool slicer_dcd =
            speed == MODEM_SPEED_9600
                ? fsk9600_demod_slicer_dcd(&rx->u.m9600, ch->slicer)
                : afsk_demod_slicer_dcd(ch->demod, ch->slicer);
        if (!slicer_dcd) {
            rx->stats.dropped++; /* bad frame with no carrier: noise, not worth reporting */
            return;
        }
        if (ch->hold_bad) {
            if (good_twin(rx, ch)) {
                rx->stats.dropped++;
            } else {
                ch->pending_len = (uint16_t)len; /* reported from ch->hdlc.buf a bit later */
                ch->pending_t = rx->t;
                rx->pending_mask |= chan_bit(rx, ch);
            }
            return;
        }
        report(rx, speed, frame, len, false);
        return;
    }

    if (ch->hold_bad) {
        ch->good_t = rx->t;
        ch->good_len = (uint16_t)len;
        for (int k = 0; k < (int)rx->nchan; k++) {
            modem_rx_chan_t *o = &rx->ch[k];
            if (o != ch && o->pending_len != 0) {
                o->pending_len = 0; /* its bad twin (any length) closed less than a bit ago */
                rx->pending_mask &= (uint8_t)~chan_bit(rx, o);
                rx->stats.dropped++;
            }
        }
    }
    /* hdlc delivers the FCS (low byte first) right after the len frame bytes */
    uint16_t fcs = (uint16_t)(frame[len] | (frame[len + 1u] << 8));
    if (seen_recently(rx, len, fcs)) {
        rx->stats.duplicates++;
        return;
    }
    report(rx, speed, frame, len, true);
}

static void on_fx25_hdlc_frame(void *ctx, const uint8_t *frame, size_t len, bool fcs_ok)
{
    modem_rx_t *rx = ctx;
    if (!fcs_ok) {
        return; /* ignore padding/partial frames inside an RS codeword */
    }
    uint16_t fcs = (uint16_t)(frame[len] | (frame[len + 1u] << 8));
    /* Account for FX.25 RS padding + parity bytes delaying completion past plain HDLC. */
    uint32_t win = frame_window(rx, len) + (uint32_t)RS_MAX_N * 8u * rx->bit_len;
    if (seen_recently_win(rx, len, fcs, win)) {
        rx->stats.duplicates++;
        return;
    }
    report(rx, (modem_speed_t)rx->speed, frame, len, true);
}

static void on_fx25_cw(void *ctx, const uint8_t *data, size_t k, int err_bytes)
{
    modem_rx_t *rx = ctx;
    if (err_bytes < 0 || data == NULL) {
        rx->stats.fx25_bad++;
        return;
    }
    rx->stats.fx25_ok++;
    rx->stats.fx25_err_bytes += (uint32_t)err_bytes;
    hdlc_rx_init(&rx->fx25_hdlc, on_fx25_hdlc_frame, rx);
    for (size_t i = 0; i < k; i++) {
        for (int b = 0; b < 8; b++) {
            hdlc_rx_bit(&rx->fx25_hdlc, (data[i] >> b) & 1);
        }
    }
}

/* Report bad frames held for a bit that no good twin cancelled. The HDLC buffer still
 * holds them: a new frame overwrites buf[0] only 8 data bits after the closing flag.
 * At 1200 the copies of one bad frame from several slicers are reported once. */
static void flush_pending(modem_rx_t *rx)
{
    if (rx->pending_mask == 0) {
        return; /* nothing held: skip loop */
    }
    uint32_t bit = rx->bit_len;
    for (int k = 0; k < (int)rx->nchan; k++) {
        modem_rx_chan_t *ch = &rx->ch[k];
        if (ch->pending_len == 0 || rx->t - ch->pending_t < bit) {
            continue;
        }
        size_t len = ch->pending_len;
        ch->pending_len = 0;
        rx->pending_mask &= (uint8_t)~chan_bit(rx, ch);
        if (rx->speed == (uint8_t)MODEM_SPEED_1200 || rx->speed == (uint8_t)MODEM_SPEED_9600) {
            if (rx->bad_seen && rx->t - rx->bad_t <= BAD_COPY_BITS * bit) {
                rx->stats.dropped++;
                continue;
            }
            rx->bad_t = rx->t;
            rx->bad_seen = true;
        }
        report(rx, (modem_speed_t)ch->speed, ch->hdlc.buf, len, false);
    }
}

static void expire(modem_rx_t *rx)
{
    uint32_t max_win = frame_window(rx, HDLC_MAX_FRAME);
    for (int i = 0; i < MODEM_RX_RECENT; i++) {
        if (rx->t - rx->recent[i].t > max_win) {
            rx->recent[i].len = 0;
        }
    }
    for (int k = 0; k < (int)rx->nchan; k++) {
        if (rx->t - rx->ch[k].good_t > max_win) {
            rx->ch[k].good_len = 0;
        }
    }
    if (rx->t - rx->bad_t > max_win) {
        rx->bad_seen = false;
    }
}

/* Demod d with n slicers feeding channels ch[0..n) of one speed. */
static void demod_init(modem_rx_t *rx, afsk_demod_t *d, modem_rx_chan_t *ch, unsigned n,
                       modem_speed_t speed, const afsk_demod_cfg_t *cfg)
{
    afsk_demod_init(d, cfg, on_bit, &ch[0]);
    for (unsigned k = 0; k < n; k++) {
        modem_rx_chan_t *c = &ch[k];
        c->rx = rx;
        c->demod = d;
        c->slicer = (uint8_t)k;
        c->speed = (uint8_t)speed;
        c->hold_bad = false;
        c->good_t = c->pending_t = 0;
        c->good_len = c->pending_len = 0;
        hdlc_rx_init(&c->hdlc, on_hdlc_frame, c);
        fx25_rx_init(&c->fx25, on_fx25_cw, rx);
        fx25_rx_set_raw_cb(&c->fx25, rx->fx25_raw_cb, rx->fx25_raw_ctx);
        afsk_demod_set_slicer_ctx(d, k, c);
    }
}

static void on_m17_frame(void *ctx, const uint8_t *ax25, size_t len, bool ok)
{
    modem_rx_t *rx = ctx;
    report(rx, MODEM_SPEED_M17, ax25, len, ok);
}

static void on_m17_dcd(void *ctx, bool on)
{
    modem_rx_t *rx = ctx;
    if (on != rx->dcd) {
        rx->dcd = on;
        if (rx->cb.dcd != NULL) {
            rx->cb.dcd(rx->cb.ctx, on);
        }
    }
}

/* keep_state: reset path (same fs and same speed). The band-pass keeps its coefficients (10-20 ms
 * of soft double math on the M4) and the demodulators their constants; only signal state is
 * cleared so the reset fits inside one 1 ms audio block. */
static void init_impl(modem_rx_t *rx, float fs, modem_speed_t speed, const modem_rx_cb_t *cb,
                      bool keep_state)
{
    static const float gains[MODEM_RX_1200_N] = MODEM_RX_1200_GAINS;

    if (!keep_state) {
        memset(&rx->u, 0, sizeof rx->u);
    }

    rx->cb = *cb;
    rx->stats.dropped = rx->stats.duplicates = 0;
    rx->stats.fx25_ok = rx->stats.fx25_err_bytes = rx->stats.fx25_bad = 0;
    hdlc_rx_init(&rx->fx25_hdlc, on_fx25_hdlc_frame, rx);
    memset(&rx->rs_scratch, 0, sizeof rx->rs_scratch);
    rx->t = 0;
    rx->dcd = false;
    rx->bad_t = 0;
    rx->bad_seen = false;
    rx->pending_mask = 0;
    rx->recent_next = 0;
    rx->level_fn = NULL;
    rx->level_ctx = NULL;
    rx->bpf_fn = NULL;
    rx->bpf_ctx = NULL;
    rx->fx25_raw_cb = NULL;
    rx->fx25_raw_ctx = NULL;
    rx->clock = NULL;
    rx->prof.bpf = rx->prof.path300 = rx->prof.path9600 = rx->prof.path_m17 = 0;
    rx->fs = fs;
    rx->twist = 0;
    rx->speed = (uint8_t)speed;
    rx->meter_x1 = 0;
    rx->meter_y1 = 0;
    rx->meter_x2 = 0;
    rx->meter_y2 = 0;
    memset(rx->recent, 0, sizeof rx->recent);

    if (keep_state) {
        if (speed == MODEM_SPEED_1200) {
            if (rx->bpf_on) {
                bpf_fir_reset(&rx->u.m1200.bpf);
            }
            afsk_demod_reset(&rx->u.m1200.demod);
        } else if (speed == MODEM_SPEED_300) {
            decim4_init(&rx->u.m300.decim);
            for (int k = 0; k < MODEM_RX_300_N; k++) {
                afsk_demod_reset(&rx->u.m300.demod[k]);
            }
        } else if (speed == MODEM_SPEED_9600) {
            fsk9600_demod_reset(&rx->u.m9600);
        } else {
            m17_demod_init(&rx->u.m17, on_m17_frame, on_m17_dcd, rx);
            m17_demod_set_can(&rx->u.m17, rx->m17_can);
        }
        for (int k = 0; k < (int)rx->nchan; k++) {
            modem_rx_chan_t *c = &rx->ch[k];
            c->good_t = c->pending_t = 0;
            c->good_len = c->pending_len = 0;
            hdlc_rx_init(&c->hdlc, on_hdlc_frame, c);
            fx25_rx_reset(&c->fx25);
        }
        return;
    }

    if (speed == MODEM_SPEED_1200) {
        rx->bit_len = (uint32_t)(fs / AFSK_BAUD + 0.5f);
        rx->nchan = MODEM_RX_1200_N;
        rx->en_300 = false;
        rx->bpf_on = MODEM_RX_BPF_HI_HZ < 0.45f * fs &&
                     bpf_fir_init(&rx->u.m1200.bpf, fs,
                                  bpf_fir_taps(fs, AFSK_BAUD, MODEM_RX_BPF_BITS),
                                  MODEM_RX_BPF_LO_HZ, MODEM_RX_BPF_HI_HZ);

        afsk_demod_cfg_t c1200 = AFSK_DEMOD_CFG_1200(fs);
        if (rx->bpf_on) {
            c1200.hpf_corner_hz = MODEM_RX_1200_HPF_HZ; /* else the default 900 Hz */
        }
        c1200.nslicers = MODEM_RX_1200_N;
        for (int k = 0; k < MODEM_RX_1200_N; k++) {
            c1200.slicer_gain[k] = gains[k];
        }
        demod_init(rx, &rx->u.m1200.demod, &rx->ch[0], MODEM_RX_1200_N, MODEM_SPEED_1200, &c1200);
        for (int k = 0; k < MODEM_RX_1200_N; k++) {
            rx->ch[k].hold_bad = MODEM_RX_1200_N > 1;
        }
    } else if (speed == MODEM_SPEED_300) {
        rx->bit_len = (uint32_t)(fs / AFSK300_BAUD + 0.5f);
        rx->nchan = MODEM_RX_300_N;
        rx->bpf_on = false;
        float fs4 = fs / 4.0f;
        afsk_demod_cfg_t c300 = afsk_demod_cfg_300(fs4, 0.0f);
        long win = (long)(c300.window_bits * fs4 / c300.baud + 0.5f); /* as in afsk_demod_init */
        rx->en_300 = AFSK300_SPACE_HZ + TUNE_MAX_HZ < 0.4f * fs4 && win <= AFSK_DEMOD_MAX_WIN;
        decim4_init(&rx->u.m300.decim);
        for (int k = 0; k < MODEM_RX_300_N; k++) {
            float off =
                ((float)k - (float)(MODEM_RX_300_N - 1) * 0.5f) * MODEM_RX_300_SPACING_HZ;
            c300 = afsk_demod_cfg_300(fs4, off);
            modem_rx_chan_t *ch = &rx->ch[k];
            demod_init(rx, &rx->u.m300.demod[k], ch, 1u, MODEM_SPEED_300, &c300);
            ch->hold_bad = MODEM_RX_300_N > 1;
        }
    } else if (speed == MODEM_SPEED_9600) {
        rx->bit_len = (uint32_t)(fs / 9600.0f + 0.5f);
        if (rx->bit_len == 0u) {
            rx->bit_len = 1u;
        }
        rx->nchan = FSK9600_MAX_SLICERS;
        rx->en_300 = false;
        rx->bpf_on = false;
        fsk9600_demod_init(&rx->u.m9600, fs, on_bit, &rx->ch[0]);
        for (unsigned k = 0u; k < FSK9600_MAX_SLICERS; k++) {
            modem_rx_chan_t *c = &rx->ch[k];
            c->rx = rx;
            c->demod = NULL;
            c->slicer = (uint8_t)k;
            c->speed = (uint8_t)MODEM_SPEED_9600;
            c->hold_bad = FSK9600_MAX_SLICERS > 1u;
            c->good_t = c->pending_t = 0u;
            c->good_len = c->pending_len = 0u;
            hdlc_rx_init(&c->hdlc, on_hdlc_frame, c);
            fx25_rx_init(&c->fx25, on_fx25_cw, rx);
            fx25_rx_set_raw_cb(&c->fx25, rx->fx25_raw_cb, rx->fx25_raw_ctx);
            fsk9600_demod_set_slicer_ctx(&rx->u.m9600, k, c);
        }
    } else {
        rx->bit_len = (uint32_t)(fs / 4800.0f + 0.5f);
        if (rx->bit_len == 0u) {
            rx->bit_len = 1u;
        }
        rx->nchan = 0u;
        rx->en_300 = false;
        rx->bpf_on = false;
        m17_demod_init(&rx->u.m17, on_m17_frame, on_m17_dcd, rx);
        m17_demod_set_can(&rx->u.m17, rx->m17_can);
    }
}

void modem_rx_init(modem_rx_t *rx, float fs, modem_speed_t speed, const modem_rx_cb_t *cb)
{
    rx->m17_can = 0u;
    init_impl(rx, fs, speed, cb, false);
}

void modem_rx_set_speed(modem_rx_t *rx, modem_speed_t speed)
{
    if (speed == (modem_speed_t)rx->speed) {
        modem_rx_reset(rx);
        return;
    }
    const modem_rx_stats_t stats = rx->stats;
    const modem_rx_cb_t cb = rx->cb;
    const modem_rx_clock_fn clock = rx->clock;
    const modem_rx_level_fn fn = rx->level_fn;
    void *const ctx = rx->level_ctx;
    const modem_rx_bpf_fn bfn = rx->bpf_fn;
    void *const bctx = rx->bpf_ctx;
    const fx25_raw_cb fcb = rx->fx25_raw_cb;
    void *const fctx = rx->fx25_raw_ctx;
    const int8_t twist = rx->twist;
    const uint8_t m17_can = rx->m17_can;
    const float fs = rx->fs;

    rx->m17_can = m17_can;
    init_impl(rx, fs, speed, &cb, false);
    rx->stats = stats;
    rx->m17_can = m17_can;
    modem_rx_set_twist(rx, twist);
    modem_rx_set_m17_can(rx, m17_can);
    modem_rx_set_level_hook(rx, fn, ctx);
    modem_rx_set_bpf_hook(rx, bfn, bctx);
    modem_rx_set_fx25_raw_cb(rx, fcb, fctx);
    rx->clock = clock;
}

modem_speed_t modem_rx_speed(const modem_rx_t *rx)
{
    return (modem_speed_t)rx->speed;
}

/* Band-pass output is computed a chunk ahead (the filter is a pure function of its input, so
 * the order does not change any result); the chunk keeps the stack cost small. */
#define BPF_CHUNK 16u

static void process_sample_1200(modem_rx_t *rx, int16_t in1200)
{
    afsk_demod_sample(&rx->u.m1200.demod, in1200);
    bool dcd = afsk_demod_dcd(&rx->u.m1200.demod);
    if (rx->level_fn != NULL) {
        float m, s;
        afsk_demod_tone_levels(&rx->u.m1200.demod, &m, &s);
        rx->level_fn(rx->level_ctx, m, s, dcd);
    }
    flush_pending(rx);
    if (dcd != rx->dcd) {
        rx->dcd = dcd;
        if (rx->cb.dcd != NULL) {
            rx->cb.dcd(rx->cb.ctx, dcd);
        }
    }
    rx->t++;
    if ((rx->t & (EXPIRE_PERIOD - 1u)) == 0) {
        expire(rx);
    }
}

/* Two cascaded 1st-order high-pass filters (a = 7/8 at 12 kHz, fc ~ 255 Hz): -29.8 dB at 50 Hz
 * mains hum and -1.4 dB (~0.85x) at 1700 Hz. Runs only when bpf_fn is attached in 300 mode. */
static int16_t meter_hpf_300(modem_rx_t *rx, int16_t y)
{
    int32_t hy1 = ((rx->meter_y1 + (int32_t)y - (int32_t)rx->meter_x1) * 7) / 8;
    rx->meter_x1 = y;
    rx->meter_y1 = hy1;
    int32_t hy2 = ((rx->meter_y2 + hy1 - rx->meter_x2) * 7) / 8;
    rx->meter_x2 = hy1;
    rx->meter_y2 = hy2;
    if (hy2 > 32767) {
        return 32767;
    }
    if (hy2 < -32768) {
        return -32768;
    }
    return (int16_t)hy2;
}

/* 1st-order DC-blocking HPF (a = 255/256 at 48 kHz -> fc ~ 30 Hz) for 9600 RX meter. */
static int16_t meter_hpf_9600(modem_rx_t *rx, int16_t y)
{
    int32_t hy = ((rx->meter_y1 + (int32_t)y - (int32_t)rx->meter_x1) * 255) / 256;
    rx->meter_x1 = y;
    rx->meter_y1 = hy;
    if (hy > 32767) {
        return 32767;
    }
    if (hy < -32768) {
        return -32768;
    }
    return (int16_t)hy;
}

void modem_rx_process(modem_rx_t *rx, const int16_t *x, size_t n)
{
    int16_t f[BPF_CHUNK];
    rx->prof.bpf = rx->prof.path300 = rx->prof.path9600 = rx->prof.path_m17 = 0;

    if (rx->speed == (uint8_t)MODEM_SPEED_M17) {
        uint32_t c0 = rx->clock != NULL ? rx->clock() : 0u;
        m17_demod_process(&rx->u.m17, x, n);
        if (rx->bpf_fn != NULL) {
            size_t hn = 0u;
            for (size_t i = 0u; i < n; i++) {
                f[hn++] = meter_hpf_9600(rx, x[i]);
                if (hn == BPF_CHUNK) {
                    rx->bpf_fn(rx->bpf_ctx, f, hn);
                    hn = 0u;
                }
            }
            if (hn > 0u) {
                rx->bpf_fn(rx->bpf_ctx, f, hn);
            }
        }
        rx->t += (uint32_t)n;
        if (rx->clock != NULL) {
            rx->prof.path_m17 = rx->clock() - c0;
        }
        return;
    }

    if (rx->speed == (uint8_t)MODEM_SPEED_9600) {
        uint32_t c0 = rx->clock != NULL ? rx->clock() : 0u;
        size_t hn = 0u;
        for (size_t i = 0u; i < n; i++) {
            fsk9600_demod_sample(&rx->u.m9600, x[i]);
            bool d9600 = fsk9600_demod_dcd(&rx->u.m9600);
            flush_pending(rx);
            if (d9600 != rx->dcd) {
                rx->dcd = d9600;
                if (rx->cb.dcd != NULL) {
                    rx->cb.dcd(rx->cb.ctx, d9600);
                }
            }
            if (rx->bpf_fn != NULL) {
                f[hn++] = meter_hpf_9600(rx, x[i]);
                if (hn == BPF_CHUNK) {
                    rx->bpf_fn(rx->bpf_ctx, f, hn);
                    hn = 0u;
                }
            }
            rx->t++;
            if ((rx->t & (EXPIRE_PERIOD - 1u)) == 0u) {
                expire(rx);
            }
        }
        if (hn > 0u) {
            rx->bpf_fn(rx->bpf_ctx, f, hn);
        }
        if (rx->clock != NULL) {
            rx->prof.path9600 = rx->clock() - c0;
        }
        return;
    }

    if (rx->speed == (uint8_t)MODEM_SPEED_1200) {
        for (size_t i = 0; i < n; i += BPF_CHUNK) {
            size_t m = n - i < BPF_CHUNK ? n - i : BPF_CHUNK;
            if (rx->bpf_on) {
                uint32_t c0 = rx->clock != NULL ? rx->clock() : 0u;
                bpf_fir_block(&rx->u.m1200.bpf, &x[i], f, m);
                if (rx->clock != NULL) {
                    rx->prof.bpf += rx->clock() - c0;
                }
            }
            if (rx->bpf_fn != NULL) {
                rx->bpf_fn(rx->bpf_ctx, rx->bpf_on ? f : &x[i], m);
            }
            for (size_t j = 0; j < m; j++) {
                process_sample_1200(rx, rx->bpf_on ? f[j] : x[i + j]);
            }
        }
        return;
    }

    if (!rx->en_300) {
        return;
    }

    size_t hn = 0;
    for (size_t i = 0; i < n; i++) {
        if (rx->u.m300.decim.phase < 3u) {
            int16_t y;
            (void)decim4_process(&rx->u.m300.decim, &x[i], 1, &y);
        } else {
            uint32_t c0 = rx->clock != NULL ? rx->clock() : 0u;
            int16_t y;
            if (decim4_process(&rx->u.m300.decim, &x[i], 1, &y) != 0) {
                bool d300 = false;
                for (int k = 0; k < MODEM_RX_300_N; k++) {
                    afsk_demod_sample(&rx->u.m300.demod[k], y);
                    d300 = d300 || afsk_demod_dcd(&rx->u.m300.demod[k]);
                }
                flush_pending(rx);
                if (d300 != rx->dcd) {
                    rx->dcd = d300;
                    if (rx->cb.dcd != NULL) {
                        rx->cb.dcd(rx->cb.ctx, d300);
                    }
                }
                if (rx->bpf_fn != NULL) {
                    f[hn++] = meter_hpf_300(rx, y);
                }
            }
            if (rx->clock != NULL) {
                rx->prof.path300 += rx->clock() - c0;
            }
            if (hn == BPF_CHUNK) {
                rx->bpf_fn(rx->bpf_ctx, f, hn);
                hn = 0;
            }
        }
        rx->t++;
        if ((rx->t & (EXPIRE_PERIOD - 1u)) == 0) {
            expire(rx);
        }
    }
    if (hn > 0u) {
        rx->bpf_fn(rx->bpf_ctx, f, hn);
    }
}

void modem_rx_get_stats(const modem_rx_t *rx, modem_rx_stats_t *out)
{
    *out = rx->stats;
}

bool modem_rx_speed_dcd(const modem_rx_t *rx, modem_speed_t speed)
{
    if ((modem_speed_t)rx->speed != speed) {
        return false;
    }
    if (speed == MODEM_SPEED_1200) {
        return afsk_demod_dcd(&rx->u.m1200.demod);
    }
    if (speed == MODEM_SPEED_9600) {
        return fsk9600_demod_dcd(&rx->u.m9600);
    }
    if (speed == MODEM_SPEED_M17) {
        return m17_demod_dcd(&rx->u.m17);
    }
    return rx->en_300 && rx->dcd;
}

void modem_rx_set_twist(modem_rx_t *rx, int8_t db)
{
    static const float gains[MODEM_RX_1200_N] = MODEM_RX_1200_GAINS;
    /* 10^(-db/60) for db in -3..9 (avoids pulling powf from libm). */
    static const float k_twist[13] = {
        1.12201845f, 1.07977516f, 1.03912230f, 1.00000000f, 0.96235063f,
        0.92611873f, 0.89125094f, 0.85769590f, 0.82540419f, 0.79432823f,
        0.76442227f, 0.73564225f, 0.70794578f,
    };
    if (db < -3) {
        db = -3;
    } else if (db > 9) {
        db = 9;
    }
    rx->twist = db;
    if (rx->speed != (uint8_t)MODEM_SPEED_1200) {
        return;
    }
    float f = k_twist[db + 3];
    afsk_demod_t *d = &rx->u.m1200.demod;
    for (int k = 0; k < MODEM_RX_1200_N; k++) {
        afsk_slicer_set_gain(&d->slicer[k], gains[k] * f, d->slicer[k].ref);
    }
}

void modem_rx_set_level_hook(modem_rx_t *rx, modem_rx_level_fn fn, void *ctx)
{
    rx->level_fn = fn;
    rx->level_ctx = ctx;
}

void modem_rx_set_bpf_hook(modem_rx_t *rx, modem_rx_bpf_fn fn, void *ctx)
{
    rx->bpf_fn = fn;
    rx->bpf_ctx = ctx;
}

void modem_rx_set_fx25_raw_cb(modem_rx_t *rx, fx25_raw_cb cb, void *ctx)
{
    rx->fx25_raw_cb = cb;
    rx->fx25_raw_ctx = ctx;
    for (int k = 0; k < (int)rx->nchan; k++) {
        fx25_rx_set_raw_cb(&rx->ch[k].fx25, cb, ctx);
    }
}

void modem_rx_reset(modem_rx_t *rx)
{
    const modem_rx_stats_t stats = rx->stats;
    const modem_rx_cb_t cb = rx->cb;
    const modem_rx_clock_fn clock = rx->clock;
    const modem_rx_level_fn fn = rx->level_fn;
    void *const ctx = rx->level_ctx;
    const modem_rx_bpf_fn bfn = rx->bpf_fn;
    void *const bctx = rx->bpf_ctx;
    const fx25_raw_cb fcb = rx->fx25_raw_cb;
    void *const fctx = rx->fx25_raw_ctx;
    const int8_t twist = rx->twist;
    const modem_speed_t speed = (modem_speed_t)rx->speed;
    init_impl(rx, rx->fs, speed, &cb, true);
    rx->stats = stats;
    if (twist != 0) {
        modem_rx_set_twist(rx, twist);
    }
    modem_rx_set_level_hook(rx, fn, ctx);
    modem_rx_set_bpf_hook(rx, bfn, bctx);
    modem_rx_set_fx25_raw_cb(rx, fcb, fctx);
    rx->clock = clock;
}

void modem_rx_set_clock(modem_rx_t *rx, modem_rx_clock_fn fn)
{
    rx->clock = fn;
}

void modem_rx_get_prof(const modem_rx_t *rx, modem_rx_prof_t *out)
{
    *out = rx->prof;
}

void modem_rx_set_m17_can(modem_rx_t *rx, uint8_t can)
{
    rx->m17_can = can & 0x0Fu;
    if (rx->speed == (uint8_t)MODEM_SPEED_M17) {
        m17_demod_set_can(&rx->u.m17, rx->m17_can);
    }
}
