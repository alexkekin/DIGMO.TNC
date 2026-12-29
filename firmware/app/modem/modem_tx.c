#include "modem_tx.h"

#include <math.h>
#include <string.h>

enum { ST_IDLE, ST_ACCESS, ST_KEYED, ST_RELEASE };
enum { SEG_LEAD, SEG_FRAME, SEG_TAIL, SEG_TONE, SEG_DONE };

static unsigned speed_baud(modem_speed_t speed)
{
    if (speed == MODEM_SPEED_300) {
        return 300u;
    }
    if (speed == MODEM_SPEED_9600 || speed == MODEM_SPEED_M17) {
        return 9600u;
    }
    return 1200u;
}

static uint32_t ms_to_samples(uint32_t ms, float fs)
{
    return (uint32_t)((float)ms * fs / 1000.0f + 0.5f);
}

/* Flags for a KISS time parameter (10 ms units) at the active baud, rounded up. */
static uint32_t param_flags(uint8_t units, modem_speed_t speed)
{
    return ((uint32_t)units * speed_baud(speed) + 799u) / 800u;
}

static void config_mod(modem_tx_t *tx, modem_speed_t speed)
{
    if (speed == MODEM_SPEED_M17) {
        m17_mod_init(&tx->mod.m17);
        m17_mod_set_cfg(&tx->mod.m17, tx->m17_can, tx->m17_tx_invert);
    } else if (speed == MODEM_SPEED_9600) {
        fsk9600_mod_init(&tx->mod.fsk9600);
    } else {
        const afsk_mod_cfg_t cfg = speed == MODEM_SPEED_300
                                       ? (afsk_mod_cfg_t)AFSK_MOD_CFG_300(tx->fs)
                                       : (afsk_mod_cfg_t)AFSK_MOD_CFG_DEFAULT(tx->fs);
        afsk_mod_init(&tx->mod.afsk, &cfg);
    }
    tx->spb = tx->fs / (float)speed_baud(speed);
    tx->speed = (uint8_t)speed;
    modem_tx_set_output(tx, tx->out_gain, tx->out_twist);
}

void modem_tx_init(modem_tx_t *tx, float fs, modem_speed_t speed, const modem_tx_src_t *src,
                   uint32_t seed)
{
    memset(tx, 0, sizeof *tx);
    tx->src = *src;
    tx->fs = fs;
    tx->out_gain = 255u;
    tx->out_twist = 50u;
    config_mod(tx, speed);
    csma_init(&tx->csma, seed);
    memset(tx->flags, 0x7E, sizeof tx->flags);
    tx->timeout_s = ms_to_samples(MODEM_TX_TIMEOUT_MS, fs);
    tx->budget_s = ms_to_samples(MODEM_TX_BURST_MS, fs);
    tx->tone_s = ms_to_samples(MODEM_TX_TONE_MS, fs);
    tx->mute_s = ms_to_samples(MODEM_TX_RX_MUTE_MS, fs);
    tx->hang_s = ms_to_samples(MODEM_TX_PTT_HANG_MS, fs);
    tx->since_release = tx->mute_s; /* not muted at start */
    tx->state = ST_IDLE;
}

bool modem_tx_set_speed(modem_tx_t *tx, modem_speed_t speed)
{
    if (!modem_tx_idle(tx)) {
        return false;
    }
    if ((modem_speed_t)tx->speed != speed) {
        config_mod(tx, speed);
    }
    return true;
}

modem_speed_t modem_tx_speed(const modem_tx_t *tx)
{
    return (modem_speed_t)tx->speed;
}

/* Hand a bit segment to the modulator, keeping the stream continuous. */
static void load(modem_tx_t *tx, const uint8_t *bits, size_t nbits)
{
    if (tx->speed == (uint8_t)MODEM_SPEED_9600) {
        if (tx->first_seg) {
            fsk9600_mod_set_scramble(&tx->mod.fsk9600,
                                     !(tx->tone && tx->tone_mode == MODEM_TX_TONE_ALT));
            fsk9600_mod_start(&tx->mod.fsk9600, bits, nbits);
            tx->first_seg = false;
        } else {
            fsk9600_mod_continue(&tx->mod.fsk9600, bits, nbits);
        }
        return;
    }
    if (tx->first_seg) {
        afsk_mod_start(&tx->mod.afsk, bits, nbits);
        tx->first_seg = false;
    } else {
        afsk_mod_continue(&tx->mod.afsk, bits, nbits);
    }
}

static void load_flags(modem_tx_t *tx)
{
    uint32_t k = tx->flags_left < 8u ? tx->flags_left : 8u;
    tx->flags_left -= k;
    load(tx, tx->flags, k * 8u);
}

static void start_tail(modem_tx_t *tx)
{
    tx->seg = SEG_TAIL;
    tx->flags_left = tx->tail_flags;
}

/* Hand the next chunk of the streamed frame to the modulator; false when the stream is over.
 * The frame is popped as soon as its last byte is encoded (the closing flag needs no data). */
static bool load_chunk(modem_tx_t *tx)
{
    if (tx->fx25_active) {
        if (tx->fx25_pos >= tx->fx25_bits) {
            tx->fx25_active = false;
            return false;
        }
        size_t rem_bits = tx->fx25_bits - tx->fx25_pos;
        size_t max_bits = sizeof tx->chunk * 8u;
        size_t nbits = rem_bits < max_bits ? rem_bits : max_bits;
        size_t nbytes = (nbits + 7u) >> 3;
        memcpy(tx->chunk, tx->fx25_buf + (tx->fx25_pos >> 3), nbytes);
        tx->fx25_pos += nbits;
        if (tx->fx25_pos >= tx->fx25_bits) {
            tx->fx25_active = false;
        }
        load(tx, tx->chunk, nbits);
        return true;
    }
    size_t nbits = hdlc_tx_stream_next(&tx->stream, tx->chunk, sizeof tx->chunk * 8u);
    if (tx->src_held && hdlc_tx_stream_frame_done(&tx->stream)) {
        tx->src_held = false;
        tx->src.pop(tx->src.ctx);
    }
    if (nbits == 0u) {
        return false;
    }
    load(tx, tx->chunk, nbits);
    return true;
}

/* Take the next frame for this burst, or go to the tail. */
static void next_frame(modem_tx_t *tx)
{
    if (tx->speed == (uint8_t)MODEM_SPEED_M17) {
        /* One M17 packet (PREAMBLE -> LSF -> PKT -> EOT) per PTT burst. */
        if (tx->burst_frames > 0u) {
            tx->seg = SEG_DONE;
            return;
        }
        for (;;) {
            uint8_t port;
            const uint8_t *data;
            size_t len;
            if (tx->test) {
                if (!tx->test_pending) {
                    tx->seg = SEG_DONE;
                    return;
                }
                tx->test_pending = false;
                if (!m17_mod_start_ax25(&tx->mod.m17, tx->test_frame, tx->test_len,
                                        tx->txdelay_ms)) {
                    tx->stats.encode_errors++;
                    tx->seg = SEG_DONE;
                    return;
                }
                tx->burst_frames = 1u;
                tx->seg = SEG_FRAME;
                return;
            }
            if (!tx->src.peek(tx->src.ctx, &port, &data, &len) || port != tx->port) {
                tx->seg = SEG_DONE;
                return;
            }
            bool ok = m17_mod_start_ax25(&tx->mod.m17, data, len, tx->txdelay_ms);
            tx->src.pop(tx->src.ctx); /* m17_mod copies into its own packet buffer */
            if (!ok) {
                tx->stats.encode_errors++;
                continue;
            }
            tx->burst_frames = 1u;
            tx->stats.frames_sent++;
            tx->seg = SEG_FRAME;
            return;
        }
    }
    for (;;) {
        uint8_t port;
        const uint8_t *data;
        size_t len;
        if (tx->test) { /* the test frame once, then the tail; the source is not touched */
            if (!tx->test_pending) {
                start_tail(tx);
                return;
            }
            tx->test_pending = false;
            hdlc_tx_stream_begin(&tx->stream, tx->test_frame, tx->test_len, 1u, 1u);
            tx->seg = SEG_FRAME;
            if (!load_chunk(tx)) { /* cannot happen: the first flag always fits */
                tx->stats.encode_errors++;
                continue;
            }
            return;
        }
        if (!tx->src.peek(tx->src.ctx, &port, &data, &len) || port != tx->port) {
            start_tail(tx);
            return;
        }
        if (tx->burst_frames > 0u) {
            float need = (float)(HDLC_TX_MAX_BITS(len, 1u, 1u) + tx->tail_flags * 8u) * tx->spb;
            if ((float)tx->keyed_s + need > (float)tx->budget_s) {
                start_tail(tx);
                return;
            }
        }
        if (len == 0u || len > KISS_MAX_DATA) {
            tx->src.pop(tx->src.ctx);
            tx->stats.encode_errors++;
            continue;
        }
        if (tx->fx25_mode != (uint8_t)FX25_MODE_OFF) {
            size_t fx_bytes = fx25_tx_encode((fx25_mode_t)tx->fx25_mode, data, len, tx->fx25_buf);
            if (fx_bytes > 0u) {
                tx->src.pop(tx->src.ctx); /* copied into fx25_buf */
                tx->fx25_active = true;
                tx->fx25_bits = fx_bytes * 8u;
                tx->fx25_pos = 0u;
                tx->burst_frames++;
                tx->stats.frames_sent++;
                tx->stats.fx25_sent++;
                tx->seg = SEG_FRAME;
                (void)load_chunk(tx);
                return;
            }
            tx->stats.fx25_fallback++;
        }
        /* The frame stays at the head of the FIFO until its last byte is encoded. */
        hdlc_tx_stream_begin(&tx->stream, data, len, 1u, 1u);
        tx->src_held = true;
        tx->burst_frames++;
        tx->stats.frames_sent++;
        tx->seg = SEG_FRAME;
        if (!load_chunk(tx)) { /* cannot happen: the first flag always fits */
            if (tx->src_held) { /* drop the frame, or the next peek would find it again */
                tx->src_held = false;
                tx->src.pop(tx->src.ctx);
            }
            tx->stats.encode_errors++;
            continue;
        }
        return;
    }
}

/* The current segment ended: load the next one (no samples are produced here). */
static void next_segment(modem_tx_t *tx)
{
    if (tx->speed == (uint8_t)MODEM_SPEED_M17) {
        if (tx->seg == SEG_LEAD) {
            next_frame(tx);
        } else if (tx->seg == SEG_FRAME) {
            tx->seg = SEG_DONE;
        }
        return;
    }
    for (;;) {
        switch (tx->seg) {
        case SEG_LEAD:
            if (tx->flags_left > 0u) {
                load_flags(tx);
                return;
            }
            next_frame(tx);
            if (tx->seg == SEG_FRAME) {
                return;
            }
            break; /* tail */
        case SEG_FRAME:
            if (load_chunk(tx)) {
                return;
            }
            next_frame(tx);
            if (tx->seg == SEG_FRAME) {
                return;
            }
            break;
        case SEG_TAIL:
            if (tx->flags_left > 0u) {
                load_flags(tx);
                return;
            }
            tx->seg = SEG_DONE;
            return;
        case SEG_TONE:
            load(tx, tx->tone_pat, sizeof tx->tone_pat * 8u);
            return;
        default:
            return;
        }
    }
}

static void key(modem_tx_t *tx, uint8_t port)
{
    tx->ptt = !tx->test;
    tx->keyed_s = 0;
    tx->port = port;
    tx->first_seg = true;
    tx->state = ST_KEYED;
}

static void start_tone(modem_tx_t *tx)
{
    uint8_t pat = tx->tone_mode == MODEM_TX_TONE_ALT ? 0x00u : 0xFFu;
    memset(tx->tone_pat, pat, sizeof tx->tone_pat);
    memcpy(tx->tone_first, tx->tone_pat, sizeof tx->tone_first);
    if (tx->tone_mode == MODEM_TX_TONE_SPACE) {
        tx->tone_first[0] = 0xFEu; /* one 0 bit: NRZI switches to space */
    }
    if (!tx->ptt) {
        key(tx, tx->port);
    } else {
        tx->state = ST_KEYED;
    }
    tx->tone = true;
    tx->tone_stop = false;
    tx->tone_left = tx->tone_s;
    tx->seg = SEG_TONE;
    tx->first_seg = true; /* a new tone starts its pattern from the beginning */
    if (tx->speed == (uint8_t)MODEM_SPEED_M17) {
        m17_mod_start_tone(&tx->mod.m17, tx->tone_mode);
        return;
    }
    load(tx, tx->tone_first, sizeof tx->tone_first * 8u);
}

void modem_tx_tone(modem_tx_t *tx, uint8_t port, uint8_t mode)
{
    if (port >= KISS_PORTS || mode > MODEM_TX_TONE_ALT) {
        return;
    }
    if (tx->hold && mode != MODEM_TX_TONE_STOP) {
        tx->stats.tones_ignored++;
        return;
    }
    /* Ignored while frames are sent, and in the release after a PTT timeout (tone already
     * cleared), so a timeout cannot be extended. */
    bool frame_burst = (tx->state == ST_KEYED || tx->state == ST_RELEASE) && !tx->tone;
    if (frame_burst) {
        if (mode != MODEM_TX_TONE_STOP) {
            tx->stats.tones_ignored++;
        }
        return;
    }
    if (mode == MODEM_TX_TONE_STOP) {
        if (tx->tone && tx->state == ST_KEYED) {
            tx->tone_stop = true;
        }
        return;
    }
    tx->stats.tones++;
    tx->tone_mode = mode;
    tx->port = port;
    start_tone(tx);
}

static void begin_release(modem_tx_t *tx, uint32_t hold)
{
    tx->state = ST_RELEASE;
    tx->hold_blocks = hold;
}

/* Produce up to n samples of the keyed activity into out. */
static void produce(modem_tx_t *tx, int16_t *out, size_t n)
{
    size_t limit = n;
    if (tx->tone) {
        if (tx->tone_stop) {
            tx->seg = SEG_DONE;
            return;
        }
        if (tx->tone_left < limit) {
            limit = tx->tone_left;
        }
    }
    size_t k = 0;
    const bool is_m17 = tx->speed == (uint8_t)MODEM_SPEED_M17;
    const bool is_9600 = tx->speed == (uint8_t)MODEM_SPEED_9600;
    while (k < limit && tx->seg != SEG_DONE) {
        size_t got = is_m17 ? m17_mod_fill(&tx->mod.m17, out + k, limit - k)
                            : (is_9600 ? fsk9600_mod_fill(&tx->mod.fsk9600, out + k, limit - k)
                                       : afsk_mod_fill(&tx->mod.afsk, out + k, limit - k));
        k += got;
        if (k < limit) {
            next_segment(tx);
        }
    }
    /* Look ahead: a segment that ended exactly at the block edge is replaced now, so a stream
     * that is over is seen as over in the block of its last sample. */
    bool busy = is_m17 ? m17_mod_busy(&tx->mod.m17)
                       : (is_9600 ? fsk9600_mod_busy(&tx->mod.fsk9600)
                                  : afsk_mod_busy(&tx->mod.afsk));
    if (tx->seg != SEG_DONE && !busy && !tx->tone) {
        next_segment(tx);
    }
    if (tx->tone) {
        tx->tone_left -= (uint32_t)k;
        if (tx->tone_left == 0u) {
            tx->seg = SEG_DONE;
        }
    }
}

bool modem_tx_process(modem_tx_t *tx, const kiss_params_t params[KISS_PORTS], bool dcd,
                      int16_t *out, size_t n)
{
    memset(out, 0, n * sizeof out[0]);
    uint8_t port;
    const uint8_t *data;
    size_t len;

    if (tx->state == ST_IDLE && !tx->hold && tx->src.peek(tx->src.ctx, &port, &data, &len)) {
        tx->state = ST_ACCESS;
        csma_reset(&tx->csma);
    }
    if (tx->state == ST_ACCESS) {
        if (tx->hold || !tx->src.peek(tx->src.ctx, &port, &data, &len)) {
            tx->state = ST_IDLE;
        } else {
            const kiss_params_t *p = &params[port < KISS_PORTS ? port : 0u];
            const csma_params_t cp = { p->persist, p->slot_time, p->full_duplex != 0u };
            /* The mute counts as busy: a station that started while we were keyed is heard only
             * after it, and keying must never start while DCD is on. */
            if (csma_block(&tx->csma, &cp, dcd || modem_tx_rx_muted(tx))) {
                key(tx, port);
                tx->tone = false;
                tx->stats.bursts++;
                tx->burst_frames = 0;
                tx->seg = SEG_LEAD;
                tx->txdelay_ms = (uint32_t)p->txdelay * 10u;
                tx->flags_left = param_flags(p->txdelay, (modem_speed_t)tx->speed);
                tx->tail_flags = (unsigned)param_flags(p->txtail, (modem_speed_t)tx->speed);
                next_segment(tx);
            }
        }
    }

    if (tx->state == ST_KEYED) {
        if (tx->keyed_s >= tx->timeout_s) {
            tx->stats.timeouts++;
            tx->timeout_ev = true;
            tx->tone = false;
            if (tx->src_held) { /* timed out inside a frame: drop it, as when it was popped at begin */
                tx->src_held = false;
                tx->src.pop(tx->src.ctx);
            }
            if (tx->test) { /* nothing is keyed: no release, no mute */
                tx->test = false;
                tx->state = ST_IDLE;
                return false;
            }
            begin_release(tx, 0u);
        } else {
            produce(tx, out, n);
            if (tx->seg == SEG_DONE && tx->test) {
                tx->test = false;
                tx->state = ST_IDLE;
                return false;
            }
            if (tx->seg == SEG_DONE) {
                /* the half still playing, then the hang time */
                begin_release(tx, 1u + (tx->hang_s + (uint32_t)n - 1u) / (uint32_t)n);
                tx->keyed_s += (uint32_t)n;
                return true; /* this block still carries audio */
            }
        }
    } else if (tx->state == ST_RELEASE) {
        if (tx->hold_blocks > 0u) {
            tx->hold_blocks--;
        } else {
            tx->ptt = false;
            tx->tone = false;
            tx->state = ST_IDLE;
            tx->since_release = 0; /* the mute window starts after the release block */
            return false;
        }
    }

    if (tx->ptt || tx->test) {
        tx->keyed_s += (uint32_t)n;
    }
    if (!tx->ptt && tx->since_release < tx->mute_s) {
        uint32_t left = tx->mute_s - tx->since_release;
        tx->since_release += (uint32_t)n < left ? (uint32_t)n : left;
    }
    return tx->ptt;
}

bool modem_tx_rx_muted(const modem_tx_t *tx)
{
    return tx->ptt || tx->since_release < tx->mute_s;
}

bool modem_tx_take_timeout(modem_tx_t *tx)
{
    bool ev = tx->timeout_ev;
    tx->timeout_ev = false;
    return ev;
}

void modem_tx_get_stats(const modem_tx_t *tx, modem_tx_stats_t *s)
{
    *s = tx->stats;
    s->csma_deferrals = tx->csma.deferrals;
}

bool modem_tx_idle(const modem_tx_t *tx)
{
    uint8_t port;
    const uint8_t *data;
    size_t len;
    return tx->state == ST_IDLE && !tx->test &&
           !tx->src.peek(tx->src.ctx, &port, &data, &len);
}

void modem_tx_hold(modem_tx_t *tx, bool on)
{
    tx->hold = on;
}

bool modem_tx_test_start(modem_tx_t *tx, uint8_t port, const uint8_t *frame, size_t len,
                         const kiss_params_t *p)
{
    if (tx->state != ST_IDLE || port >= KISS_PORTS || len == 0u || len > KISS_MAX_DATA) {
        return false;
    }
    tx->test = true;
    tx->test_pending = true;
    tx->test_frame = frame;
    tx->test_len = len;
    key(tx, port);
    tx->tone = false;
    tx->burst_frames = 0;
    tx->seg = SEG_LEAD;
    tx->txdelay_ms = (uint32_t)p->txdelay * 10u;
    tx->flags_left = param_flags(p->txdelay, (modem_speed_t)tx->speed);
    tx->tail_flags = (unsigned)param_flags(p->txtail, (modem_speed_t)tx->speed);
    next_segment(tx);
    return true;
}

bool modem_tx_test_busy(const modem_tx_t *tx)
{
    return tx->test;
}

void modem_tx_set_output(modem_tx_t *tx, uint8_t gain, uint8_t twist)
{
    /* 10^(-0.005 * (hi*16 + lo)) for d = 255 - gain in 0..255 (avoids powf from libm). */
    static const float k_hi[16] = {
        1.00000000f, 0.83176377f, 0.69183097f, 0.57543994f,
        0.47863009f, 0.39810717f, 0.33113112f, 0.27542287f,
        0.22908677f, 0.19054607f, 0.15848932f, 0.13182567f,
        0.10964782f, 0.09120108f, 0.07585776f, 0.06309573f,
    };
    static const float k_lo[16] = {
        1.00000000f, 0.98855309f, 0.97723722f, 0.96605088f,
        0.95499259f, 0.94406088f, 0.93325430f, 0.92257143f,
        0.91201084f, 0.90157114f, 0.89125094f, 0.88104887f,
        0.87096359f, 0.86099375f, 0.85113804f, 0.84139514f,
    };
    if (twist > 100u) {
        twist = 100u;
    }
    tx->out_gain = gain;
    tx->out_twist = twist;
    unsigned d = 255u - gain;
    float base = AFSK_MOD_AMPLITUDE * k_hi[d >> 4] * k_lo[d & 15u];
    if (tx->speed == (uint8_t)MODEM_SPEED_M17) {
        m17_mod_set_amplitude(&tx->mod.m17, base);
        return;
    }
    if (tx->speed == (uint8_t)MODEM_SPEED_9600) {
        fsk9600_mod_set_amplitude(&tx->mod.fsk9600, base);
        return;
    }
    float m = (100.0f - (float)twist) / 50.0f;
    float s = (float)twist / 50.0f;
    tx->mod.afsk.amp_mark = base * (m < 1.0f ? m : 1.0f);
    tx->mod.afsk.amp_space = base * (s < 1.0f ? s : 1.0f);
}

void modem_tx_set_m17_cfg(modem_tx_t *tx, uint8_t can, bool tx_invert)
{
    tx->m17_can = can & 0x0Fu;
    tx->m17_tx_invert = tx_invert;
    if (tx->speed == (uint8_t)MODEM_SPEED_M17) {
        m17_mod_set_cfg(&tx->mod.m17, tx->m17_can, tx->m17_tx_invert);
    }
}

void modem_tx_set_fx25(modem_tx_t *tx, uint8_t mode)
{
    tx->fx25_mode = mode <= (uint8_t)FX25_MODE_AUTO ? mode : (uint8_t)FX25_MODE_OFF;
}
