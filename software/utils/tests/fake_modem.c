#include "fake_modem.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "interrupt.h"
#include "kiss_hw.h"
#include "stat_names.h"
#include "tnc_stat_ids.h"

#define NO_CHUNK ((size_t)-1)

static const kiss_params_t KISS_DEFAULTS = KISS_PARAMS_DEFAULT;

/* ---- output queue ---- */

static void die(const char *what)
{
    fprintf(stderr, "fake_modem: %s\n", what);
    abort();
}

static void queue_frame(fake_modem_t *fm, uint64_t at, uint8_t cb, const uint8_t *data, size_t n)
{
    uint8_t enc[KISS_ENC_MAX];
    size_t len = kiss_encode_cmd(cb, data, n, enc, sizeof enc);
    if (len == 0) {
        die("frame too long");
    }
    if (fm->nchunks == FAKE_OUT_CHUNKS || fm->out_used + len > FAKE_OUT_BYTES) {
        die("output queue full");
    }
    memcpy(&fm->out[fm->out_used], enc, len);
    fm->chunks[fm->nchunks++] = (fake_chunk_t){at, (uint16_t)fm->out_used, (uint16_t)len};
    fm->out_used += len;
}

/* Earliest chunk (first queued on a tie), or NO_CHUNK. */
static size_t earliest(const fake_modem_t *fm)
{
    size_t best = NO_CHUNK;
    for (size_t i = 0; i < fm->nchunks; i++) {
        if (best == NO_CHUNK || fm->chunks[i].at < fm->chunks[best].at) {
            best = i;
        }
    }
    return best;
}

/* Remove m bytes at the start of chunk k (the whole chunk when m == its length). */
static void consume(fake_modem_t *fm, size_t k, size_t m)
{
    size_t off = fm->chunks[k].off;
    memmove(&fm->out[off], &fm->out[off + m], fm->out_used - off - m);
    fm->out_used -= m;
    for (size_t i = 0; i < fm->nchunks; i++) {
        if (fm->chunks[i].off > off) {
            fm->chunks[i].off = (uint16_t)(fm->chunks[i].off - m);
        }
    }
    fm->chunks[k].len = (uint16_t)(fm->chunks[k].len - m);
    if (fm->chunks[k].len == 0) {
        memmove(&fm->chunks[k], &fm->chunks[k + 1], (fm->nchunks - k - 1) * sizeof fm->chunks[0]);
        fm->nchunks--;
    }
}

/* ---- replies ---- */

static void push_ui(fake_modem_t *fm, uint8_t port, uint64_t at)
{
    /* N0CALL>APDIGM UI frame, info "fake traffic". */
    static const char dst[] = "APDIGM", src[] = "N0CALL", info[] = "fake traffic";
    uint8_t f[14 + 2 + sizeof info - 1];
    for (int i = 0; i < 6; i++) {
        f[i] = (uint8_t)(dst[i] << 1);
        f[7 + i] = (uint8_t)(src[i] << 1);
    }
    f[6] = 0x60;
    f[13] = 0x61;
    f[14] = 0x03;
    f[15] = 0xF0;
    memcpy(&f[16], info, sizeof info - 1);
    queue_frame(fm, at, (uint8_t)(port << 4 | KISS_CMD_DATA), f, sizeof f);
}

/* A SetHardware reply on port, extra_ms after the reply delay. */
static void reply_at(fake_modem_t *fm, uint8_t port, int extra_ms, const uint8_t *data, size_t n)
{
    if (fm->mute) {
        return;
    }
    uint64_t at = fm->now + (uint64_t)(fm->reply_delay_ms + extra_ms);
    for (int i = 0; i < fm->data_between_replies; i++) {
        push_ui(fm, port, at);
    }
    queue_frame(fm, at, (uint8_t)(port << 4 | KISS_CMD_SETHW), data, n);
}

static void reply(fake_modem_t *fm, uint8_t port, const uint8_t *data, size_t n)
{
    reply_at(fm, port, 0, data, n);
}

static void reply_u8(fake_modem_t *fm, uint8_t port, uint8_t sub, uint8_t v)
{
    const uint8_t d[] = {sub, v};
    reply(fm, port, d, sizeof d);
}

static void reply_u16(fake_modem_t *fm, uint8_t port, uint8_t sub, uint16_t v)
{
    const uint8_t d[] = {sub, (uint8_t)(v >> 8), (uint8_t)v};
    reply(fm, port, d, sizeof d);
}

static void reply_str(fake_modem_t *fm, uint8_t port, uint8_t sub, const char *s)
{
    uint8_t d[64];
    size_t n = strlen(s);
    d[0] = sub;
    memcpy(&d[1], s, n);
    reply(fm, port, d, n + 1);
}

static void level_frame(fake_modem_t *fm, uint8_t port, int extra_ms)
{
    /* Vpp 32760, avg 32768, min 16384, max 49144 */
    if (fm->no_level) {
        return;
    }
    const uint8_t d[] = {KISS_HW_POLL_INPUT_LEVEL, 0x7F, 0xF8, 0x80, 0x00,
                         0x40, 0x00, 0xBF, 0xF8};
    reply_at(fm, port, extra_ms, d, sizeof d);
}

static void reply_stats(fake_modem_t *fm, uint8_t port)
{
    unsigned id = 1;
    do {
        uint8_t d[2 + KISS_HW_STATS_PER_FRAME * 5];
        size_t n = 0;
        d[n++] = KISS_HW_STATS;
        d[n++] = 0x01;
        for (unsigned r = 0; r < KISS_HW_STATS_PER_FRAME && id <= fm->nstats; r++, id++) {
            uint32_t v = fm->stats[id];
            if (id == TNC_STAT_TX_TONES) {
                uint64_t boundary = fm->now / 1000u * 1000u;
                for (int k = 0; k < fm->ntone_times; k++) {
                    v += fm->tone_times[k] < boundary;
                }
            }
            d[n++] = (uint8_t)id;
            d[n++] = (uint8_t)(v >> 24);
            d[n++] = (uint8_t)(v >> 16);
            d[n++] = (uint8_t)(v >> 8);
            d[n++] = (uint8_t)v;
        }
        reply(fm, port, d, n);
    } while (id <= fm->nstats);
    if (fm->nstats != 0u && fm->nstats % KISS_HW_STATS_PER_FRAME == 0u) { /* as the firmware: an empty last frame */
        const uint8_t e[2] = {KISS_HW_STATS, 0x01};
        reply(fm, port, e, sizeof e);
    }
}

static void reset_stats(fake_modem_t *fm)
{
    for (unsigned id = 1; id <= fm->nstats; id++) {
        const stat_info_t *si = stat_info((uint8_t)id);
        if (si == NULL || si->kind == STAT_COUNTER) {
            fm->stats[id] = 0;
        }
    }
}

static uint8_t clamp_u8(unsigned v, unsigned max)
{
    return (uint8_t)(v > max ? max : v);
}

static void get_all(fake_modem_t *fm, uint8_t port);

/* One SetHardware request (len >= 1). */
static void on_hw(void *ctx, uint8_t port, const uint8_t *d, size_t len)
{
    fake_modem_t *fm = ctx;
    kiss_params_t *kp = &fm->dec.params[port];
    fm->streaming = false; /* any SetHardware frame stops the level stream */
    switch (d[0]) {
    case KISS_HW_GET_API_VERSION:      reply_u16(fm, port, d[0], KISS_HW_API_VERSION); break;
    case KISS_HW_GET_FIRMWARE_VERSION: reply_str(fm, port, d[0], fm->fw); break;
    case KISS_HW_GET_HARDWARE_VERSION: reply_str(fm, port, d[0], fm->hw); break;
    case KISS_HW_GET_SERIAL_NUMBER:    reply_str(fm, port, d[0], fm->serial); break;
    case KISS_HW_GET_CAPABILITIES:     reply_u16(fm, port, d[0], KISS_HW_CAPS); break;
    case KISS_HW_GET_MIN_INPUT_GAIN:   reply_u16(fm, port, d[0], 0); break;
    case KISS_HW_GET_MAX_INPUT_GAIN:   reply_u16(fm, port, d[0], TNC_INPUT_GAIN_MAX); break;
    case KISS_HW_GET_MIN_INPUT_TWIST:  reply_u8(fm, port, d[0], (uint8_t)TNC_INPUT_TWIST_MIN); break;
    case KISS_HW_GET_MAX_INPUT_TWIST:  reply_u8(fm, port, d[0], (uint8_t)TNC_INPUT_TWIST_MAX); break;
    case KISS_HW_GET_PTT_CHANNEL:      reply_u8(fm, port, d[0], fm->ptt); break;
    case KISS_HW_GET_OUTPUT_GAIN:      reply_u16(fm, port, d[0], fm->output_gain); break;
    case KISS_HW_GET_INPUT_GAIN:       reply_u16(fm, port, d[0], fm->input_gain); break;
    case KISS_HW_GET_OUTPUT_TWIST:     reply_u8(fm, port, d[0], fm->output_twist); break;
    case KISS_HW_GET_INPUT_TWIST:      reply_u8(fm, port, d[0], (uint8_t)fm->input_twist); break;
    case KISS_HW_GET_PASSALL:          reply_u8(fm, port, d[0], fm->passall); break;
    case KISS_HW_GET_TXDELAY:          reply_u8(fm, port, d[0], kp->txdelay); break;
    case KISS_HW_GET_PERSIST:          reply_u8(fm, port, d[0], kp->persist); break;
    case KISS_HW_GET_TIMESLOT:         reply_u8(fm, port, d[0], kp->slot_time); break;
    case KISS_HW_GET_TXTAIL:           reply_u8(fm, port, d[0], kp->txtail); break;
    case KISS_HW_GET_DUPLEX:           reply_u8(fm, port, d[0], kp->full_duplex); break;
    case KISS_HW_GET_ALL_VALUES:       get_all(fm, port); break;
    case KISS_HW_SET_OUTPUT_GAIN:
        if (len >= 3) {
            fm->output_gain = clamp_u8((unsigned)(d[1] << 8 | d[2]), 255);
            reply_u16(fm, port, KISS_HW_GET_OUTPUT_GAIN, fm->output_gain);
        }
        break;
    case KISS_HW_SET_INPUT_GAIN:
        if (len >= 3) {
            unsigned max = TNC_INPUT_GAIN_MAX;
            if (fm->clamp_gain_max >= 0 && (unsigned)fm->clamp_gain_max < max) {
                max = (unsigned)fm->clamp_gain_max;
            }
            fm->input_gain = clamp_u8((unsigned)(d[1] << 8 | d[2]), max);
            reply_u16(fm, port, KISS_HW_GET_INPUT_GAIN, fm->input_gain);
        }
        break;
    case KISS_HW_SET_OUTPUT_TWIST:
        if (len >= 2) {
            fm->output_twist = clamp_u8(d[1], TNC_OUTPUT_TWIST_MAX);
            reply_u8(fm, port, KISS_HW_GET_OUTPUT_TWIST, fm->output_twist);
        }
        break;
    case KISS_HW_SET_INPUT_TWIST:
        if (len >= 2) {
            int t = (int8_t)d[1];
            t = t < TNC_INPUT_TWIST_MIN ? TNC_INPUT_TWIST_MIN : t;
            t = t > TNC_INPUT_TWIST_MAX ? TNC_INPUT_TWIST_MAX : t;
            fm->input_twist = (int8_t)t;
            reply_u8(fm, port, KISS_HW_GET_INPUT_TWIST, (uint8_t)fm->input_twist);
        }
        break;
    case KISS_HW_SET_PTT_CHANNEL:
        if (len >= 2) {
            fm->ptt = d[1] != 0;
        }
        break;
    case KISS_HW_LOOPBACK:
        if (len >= 2 && (d[1] == KISS_HW_LOOPBACK_STOP ||
                         (d[1] == KISS_HW_LOOPBACK_START && !fm->loopback_silent))) {
            uint8_t t[2 + 6] = {KISS_HW_LOOPBACK, KISS_HW_LOOPBACK_START};
            memcpy(&t[2], fm->loopback_reply, 6);
            if (d[1] == KISS_HW_LOOPBACK_STOP) {
                t[2] = 1; /* stopped */
            }
            reply(fm, port, t, sizeof t);
        }
        break;
    case KISS_HW_BOOT:
        if (len >= 2 && d[1] == KISS_HW_BOOT_ENTER) {
            if (!fm->boot_silent) {
                const uint8_t t[] = {KISS_HW_BOOT, KISS_HW_BOOT_ENTER};
                reply(fm, port, t, sizeof t);
            }
            fm->boot_requested = true;
            fm->mute = true; /* reset: nothing more from this firmware */
        }
        break;
    case KISS_HW_METER:
        if (len >= 2 && !fm->meter_silent && d[1] <= KISS_HW_METER_GET) {
            uint8_t st = fm->meter_on ? KISS_HW_METER_ON : KISS_HW_METER_OFF;
            if (d[1] == KISS_HW_METER_STOP) {
                fm->meter_on = false;
                st = KISS_HW_METER_OFF;
            } else if (d[1] == KISS_HW_METER_START) {
                if (fm->meter_busy) {
                    st = KISS_HW_METER_BUSY;
                } else {
                    fm->meter_on = true;
                    st = KISS_HW_METER_ON;
                }
            }
            if (fm->meter_reply_status >= 0) {
                st = (uint8_t)fm->meter_reply_status;
            }
            const uint8_t t[3] = {KISS_HW_METER, d[1], st};
            reply(fm, port, t, sizeof t);
        }
        break;
    case KISS_HW_DIGI:
        if (len >= 2 && d[1] == KISS_HW_DIGI_GET_CALL) {
            uint8_t t[2 + 16] = {KISS_HW_DIGI, KISS_HW_DIGI_GET_CALL};
            size_t n = strlen(fm->digi_call);
            memcpy(&t[2], fm->digi_call, n);
            reply(fm, port, t, 2 + n);
        } else if (len >= 2 && d[1] == KISS_HW_DIGI_SET_CALL) {
            uint8_t t[3] = {KISS_HW_DIGI, KISS_HW_DIGI_SET_CALL, 0};
            if (!fm->digi_reject && len - 2 < sizeof fm->digi_call) {
                memcpy(fm->digi_call, &d[2], len - 2);
                fm->digi_call[len - 2] = '\0';
                t[2] = 1;
            }
            reply(fm, port, t, sizeof t);
        } else if (len >= 2 && d[1] == KISS_HW_DIGI_GET_STATE) {
            const uint8_t t[] = {KISS_HW_DIGI, KISS_HW_DIGI_GET_STATE, fm->digi_jumper};
            reply(fm, port, t, sizeof t);
        }
        break;
    case KISS_HW_SET_PASSALL:
        if (len >= 2) {
            fm->passall = d[1] != 0;
            reply_u8(fm, port, KISS_HW_GET_PASSALL, fm->passall);
        }
        break;
    case KISS_HW_SAVE:
    case KISS_HW_SAVE_EEPROM_SETTINGS:
        if (!fm->save_fails) {
            const uint8_t ok[] = {KISS_HW_OK, KISS_HW_SAVE_EEPROM_SETTINGS};
            reply_at(fm, port, 20, ok, sizeof ok);
        }
        break;
    case KISS_HW_POLL_INPUT_LEVEL:
        reply_u8(fm, port, KISS_HW_POLL_INPUT_LEVEL, 0);
        level_frame(fm, port, 100);
        break;
    case KISS_HW_STREAM_INPUT_LEVEL:
        fm->streaming = true;
        fm->stream_port = port;
        fm->stream_next = fm->now + 100;
        break;
    case KISS_HW_SEND_MARK:
    case KISS_HW_SEND_SPACE:
    case KISS_HW_SEND_BOTH:
        if (!fm->ignore_tones) {
            if (fm->slow_tone_stat && fm->ntone_times < 16) {
                fm->tone_times[fm->ntone_times++] = fm->now;
            } else {
                fm->stats[TNC_STAT_TX_TONES]++;
            }
        }
        break;
    case KISS_HW_ADJUST_INPUT_LEVELS:
        if (fm->adjust_result >= 0) {
            fm->input_gain = (uint8_t)fm->adjust_result;
            const uint8_t g[] = {KISS_HW_GET_INPUT_GAIN, 0, fm->input_gain};
            reply_at(fm, port, 2000, g, sizeof g);
            if (!fm->save_fails) {
                const uint8_t ok[] = {KISS_HW_OK, KISS_HW_SAVE_EEPROM_SETTINGS};
                reply_at(fm, port, 2050, ok, sizeof ok);
            }
        }
        break;
    case KISS_HW_POLL_INPUT_TWIST: {
        if (fm->no_twist) {
            break;
        }
        const uint8_t t[] = {KISS_HW_POLL_INPUT_TWIST,
                             (uint8_t)((uint16_t)fm->twist_mark >> 8), (uint8_t)fm->twist_mark,
                             (uint8_t)((uint16_t)fm->twist_space >> 8), (uint8_t)fm->twist_space};
        reply_at(fm, port, 5000, t, sizeof t);
        break;
    }
    case KISS_HW_EXTENDED:
        if (len >= 2 && d[1] == KISS_HW_EXT_GET_MODEM_TYPE) {
            const uint8_t t[] = {KISS_HW_EXTENDED, KISS_HW_EXT_GET_MODEM_TYPE, fm->modem_type};
            reply(fm, port, t, sizeof t);
        } else if (len >= 3 && d[1] == KISS_HW_EXT_SET_MODEM_TYPE) {
            if (d[2] == KISS_HW_MODEM_1200 || d[2] == KISS_HW_MODEM_300 ||
                d[2] == KISS_HW_MODEM_9600 ||
                (!fm->no_m17 && d[2] == KISS_HW_MODEM_M17)) {
                fm->modem_type = d[2];
            }
            const uint8_t t[] = {KISS_HW_EXTENDED, KISS_HW_EXT_GET_MODEM_TYPE, fm->modem_type};
            reply(fm, port, t, sizeof t);
        } else if (len >= 2 && d[1] == KISS_HW_EXT_GET_MODEM_TYPES) {
            if (fm->no_m17) {
                const uint8_t t[] = {KISS_HW_EXTENDED, KISS_HW_EXT_GET_MODEM_TYPES,
                                     KISS_HW_MODEM_1200, KISS_HW_MODEM_300, KISS_HW_MODEM_9600};
                reply(fm, port, t, sizeof t);
            } else {
                const uint8_t t[] = {KISS_HW_EXTENDED, KISS_HW_EXT_GET_MODEM_TYPES,
                                     KISS_HW_MODEM_1200, KISS_HW_MODEM_300, KISS_HW_MODEM_9600,
                                     KISS_HW_MODEM_M17};
                reply(fm, port, t, sizeof t);
            }
        }
        break;
    case KISS_HW_M17:
        if (!fm->no_m17 && len >= 2) {
            if (d[1] == KISS_HW_M17_GET) {
                const uint8_t t[] = {KISS_HW_M17, KISS_HW_M17_GET, fm->m17_can, fm->m17_tx_invert};
                reply(fm, port, t, sizeof t);
            } else if (d[1] == KISS_HW_M17_SET && len >= 4) {
                fm->m17_can = clamp_u8(d[2], TNC_M17_CAN_MAX);
                fm->m17_tx_invert = d[3] != 0 ? 1u : 0u;
                const uint8_t t[] = {KISS_HW_M17, KISS_HW_M17_GET, fm->m17_can, fm->m17_tx_invert};
                reply(fm, port, t, sizeof t);
            }
        }
        break;
    case KISS_HW_STATS:
        if (len >= 2 && d[1] == 0x00) {
            const uint8_t v[] = {KISS_HW_STATS, 0x00, fm->stats_format};
            reply(fm, port, v, sizeof v);
        } else if (len >= 2 && d[1] == 0x01) {
            if (fm->no_stats) {
                break;
            }
            reply_stats(fm, port);
        } else if (len >= 2 && d[1] == 0x02) {
            reset_stats(fm);
            const uint8_t v[] = {KISS_HW_STATS, 0x02};
            reply(fm, port, v, sizeof v);
        }
        break;
    default: /* 0A stop, 0B reset, unknown: no reply */
        break;
    }
}

static void get_all(fake_modem_t *fm, uint8_t port)
{
    static const uint8_t order[] = {
        KISS_HW_GET_API_VERSION, KISS_HW_GET_FIRMWARE_VERSION, KISS_HW_GET_HARDWARE_VERSION,
        KISS_HW_GET_SERIAL_NUMBER, KISS_HW_GET_OUTPUT_GAIN, KISS_HW_GET_OUTPUT_TWIST,
        KISS_HW_GET_INPUT_GAIN, KISS_HW_GET_INPUT_TWIST, KISS_HW_GET_TXDELAY,
        KISS_HW_GET_PERSIST, KISS_HW_GET_TIMESLOT, KISS_HW_GET_TXTAIL, KISS_HW_GET_DUPLEX,
        KISS_HW_GET_PTT_CHANNEL, KISS_HW_GET_PASSALL, KISS_HW_GET_CAPABILITIES,
        KISS_HW_GET_MIN_INPUT_GAIN, KISS_HW_GET_MAX_INPUT_GAIN, KISS_HW_GET_MIN_INPUT_TWIST,
        KISS_HW_GET_MAX_INPUT_TWIST};
    for (size_t i = 0; i < sizeof order; i++) {
        on_hw(fm, port, &order[i], 1);
    }
    const uint8_t type[] = {KISS_HW_EXTENDED, 0x81};
    const uint8_t types[] = {KISS_HW_EXTENDED, 0x83};
    on_hw(fm, port, type, sizeof type);
    on_hw(fm, port, types, sizeof types);
}

/* ---- transport ---- */

static void record(fake_modem_t *fm)
{
    const kiss_dec_t *d = &fm->dec;
    if (fm->nsent == FAKE_SENT_MAX) { /* keep the latest frames */
        memmove(&fm->sent[0], &fm->sent[1], (FAKE_SENT_MAX - 1) * sizeof fm->sent[0]);
        fm->nsent--;
    }
    link_frame_t *f = &fm->sent[fm->nsent++];
    f->port = (uint8_t)(d->buf[0] >> 4);
    f->cmd = (uint8_t)(d->buf[0] & 0x0Fu);
    f->len = d->len - 1;
    memcpy(f->data, &d->buf[1], f->len);
}

static int fm_write(transport_t *t, const uint8_t *buf, size_t n)
{
    fake_modem_t *fm = (fake_modem_t *)t;
    memcpy(fm->dec.params, fm->kiss, sizeof fm->kiss);
    for (size_t i = 0; i < n; i++) {
        /* A FEND completes the frame in the decoder's buffer: record it before dispatch. */
        if (buf[i] == KISS_FEND && fm->dec.synced && !fm->dec.discard && !fm->dec.esc &&
            fm->dec.len > 0) {
            record(fm);
        }
        kiss_dec_feed(&fm->dec, &buf[i], 1);
    }
    memcpy(fm->kiss, fm->dec.params, sizeof fm->kiss);
    return 0;
}

static long fm_read(transport_t *t, uint8_t *buf, size_t max, int timeout_ms)
{
    fake_modem_t *fm = (fake_modem_t *)t;
    uint64_t limit = fm->now + (uint64_t)(timeout_ms > 0 ? timeout_ms : 0);

    if (fm->fail_read_at_ms >= 0 && fm->now >= (uint64_t)fm->fail_read_at_ms) {
        return -1;
    }
    size_t k = earliest(fm);
    if (fm->streaming && fm->stream_next <= limit &&
        (k == NO_CHUNK || fm->stream_next <= fm->chunks[k].at)) {
        uint64_t saved = fm->now;
        fm->now = fm->stream_next; /* level_frame queues at now */
        level_frame(fm, fm->stream_port, -fm->reply_delay_ms);
        fm->now = saved;
        fm->stream_next += 100;
        k = earliest(fm);
    }
    uint64_t chunk_at = k == NO_CHUNK ? UINT64_MAX : fm->chunks[k].at;
    if (chunk_at < fm->now) {
        chunk_at = fm->now;
    }
    if (fm->fail_read_at_ms >= 0 && (uint64_t)fm->fail_read_at_ms <= limit &&
        (uint64_t)fm->fail_read_at_ms <= chunk_at) {
        fm->now = (uint64_t)fm->fail_read_at_ms;
        return -1;
    }
    if (fm->interrupt_at_ms >= 0 && !fm->interrupt_fired &&
        (uint64_t)fm->interrupt_at_ms <= limit && (uint64_t)fm->interrupt_at_ms <= chunk_at) {
        fm->interrupt_fired = true;
        if ((uint64_t)fm->interrupt_at_ms > fm->now) {
            fm->now = (uint64_t)fm->interrupt_at_ms;
        }
        digmo_interrupted = 1;
        return 0;
    }
    if (k == NO_CHUNK || chunk_at > limit) {
        fm->now = limit;
        return 0;
    }
    fm->now = chunk_at;
    size_t m = fm->chunks[k].len < max ? fm->chunks[k].len : max;
    memcpy(buf, &fm->out[fm->chunks[k].off], m);
    consume(fm, k, m);
    return (long)m;
}

static uint64_t fm_now(transport_t *t)
{
    return ((fake_modem_t *)t)->now;
}

static void fm_close(transport_t *t)
{
    (void)t;
}

void fake_modem_init(fake_modem_t *fm)
{
    memset(fm, 0, sizeof *fm);
    fm->t = (transport_t){fm_write, fm_read, fm_now, fm_close};
    snprintf(fm->hw, sizeof fm->hw, "%s", KISS_HW_HW_VERSION);
    snprintf(fm->fw, sizeof fm->fw, "%s", KISS_HW_FW_VERSION);
    snprintf(fm->serial, sizeof fm->serial, "%s", "0123456789ABCDEF01234567");
    fm->modem_type = KISS_HW_MODEM_1200;
    fm->input_gain = 0;
    fm->output_gain = 255;
    fm->output_twist = 50;
    fm->input_twist = 0;
    fm->passall = 0;
    fm->kiss[0] = KISS_DEFAULTS;
    fm->nstats = TNC_STAT_COUNT - 1;
    for (unsigned id = 0; id < sizeof fm->stats / sizeof fm->stats[0]; id++) {
        fm->stats[id] = id < TNC_STAT_SAFE_MODE ? id * 10u : 0u; /* safe-mode ids: none */
    }
    fm->stats_format = KISS_HW_STATS_VERSION;
    fm->adjust_result = 3;
    fm->clamp_gain_max = -1;
    fm->twist_mark = (int16_t)0x8000;
    fm->twist_space = (int16_t)0x8000;
    fm->reply_delay_ms = 0;
    fm->fail_read_at_ms = -1;
    fm->interrupt_at_ms = -1;
    fm->meter_reply_status = -1;
    kiss_dec_init(&fm->dec, NULL, NULL);
    kiss_dec_set_hw(&fm->dec, on_hw, fm);
    digmo_interrupted = 0;
}

void fake_modem_push_data(fake_modem_t *fm, uint8_t port, const uint8_t *frame, size_t n,
                          int at_ms)
{
    queue_frame(fm, (uint64_t)at_ms, (uint8_t)(port << 4 | KISS_CMD_DATA), frame, n);
}

int fake_modem_count_sent(const fake_modem_t *fm, uint8_t cmd, uint8_t first)
{
    int c = 0;
    for (int i = 0; i < fm->nsent; i++) {
        if (fm->sent[i].cmd == cmd && fm->sent[i].len >= 1 && fm->sent[i].data[0] == first) {
            c++;
        }
    }
    return c;
}
