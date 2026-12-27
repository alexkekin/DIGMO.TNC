#include "kiss.h"

#include <string.h>

static const kiss_params_t DEFAULTS = KISS_PARAMS_DEFAULT;

void kiss_dec_init(kiss_dec_t *d, kiss_data_fn on_data, void *ctx)
{
    memset(d, 0, sizeof *d);
    d->on_data = on_data;
    d->ctx = ctx;
    for (unsigned p = 0; p < KISS_PORTS; p++) {
        d->params[p] = DEFAULTS;
    }
}

void kiss_dec_set_hw(kiss_dec_t *d, kiss_hw_fn on_hw, void *ctx)
{
    d->on_hw = on_hw;
    d->hw_ctx = ctx;
}

static void set_param(kiss_dec_t *d, kiss_params_t *p, uint8_t cmd)
{
    if (d->len < 2u) {
        d->stats.no_value++;
        return;
    }
    uint8_t v = d->buf[1];
    switch (cmd) {
    case KISS_CMD_TXDELAY:    p->txdelay = v; break;
    case KISS_CMD_P:          p->persist = v; break;
    case KISS_CMD_SLOTTIME:   p->slot_time = v; break;
    case KISS_CMD_TXTAIL:     p->txtail = v; break;
    default:                  p->full_duplex = v; break; /* KISS_CMD_FULLDUPLEX */
    }
    d->stats.param_frames++;
}

/* A complete, well-formed frame of d->len bytes (d->len >= 1) is in d->buf. */
static void dispatch(kiss_dec_t *d)
{
    uint8_t cb = d->buf[0];
    if (cb == KISS_CMD_RETURN) {
        d->stats.ignored++;
        return;
    }
    uint8_t port = (uint8_t)(cb >> 4);
    uint8_t cmd = (uint8_t)(cb & 0x0Fu);
    if (port >= KISS_PORTS) {
        d->stats.ignored++;
        return;
    }
    switch (cmd) {
    case KISS_CMD_DATA:
        if (d->len < 2u) {
            d->stats.ignored++;
            return;
        }
        d->stats.data_frames++;
        if (d->on_data != NULL) {
            d->on_data(d->ctx, port, &d->buf[1], d->len - 1u);
        }
        break;
    case KISS_CMD_TXDELAY:
    case KISS_CMD_P:
    case KISS_CMD_SLOTTIME:
    case KISS_CMD_TXTAIL:
    case KISS_CMD_FULLDUPLEX:
        set_param(d, &d->params[port], cmd);
        break;
    case KISS_CMD_SETHW:
        if (d->len < 2u) {
            d->stats.no_value++;
            return;
        }
        d->stats.hw_frames++;
        if (d->on_hw != NULL) {
            d->on_hw(d->hw_ctx, port, &d->buf[1], d->len - 1u);
        }
        break;
    default: /* unknown commands */
        d->stats.ignored++;
        break;
    }
}

static void put(kiss_dec_t *d, uint8_t b)
{
    if (d->len >= sizeof d->buf) {
        d->stats.too_long++;
        d->discard = true;
        return;
    }
    d->buf[d->len++] = b;
}

static void end_frame(kiss_dec_t *d)
{
    if (!d->discard && d->len > 0u) {
        dispatch(d);
    }
    d->len = 0;
    d->esc = false;
    d->discard = false;
}

void kiss_dec_feed(kiss_dec_t *d, const uint8_t *bytes, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        uint8_t b = bytes[i];
        if (b == KISS_FEND) {
            if (d->esc && !d->discard) {
                d->stats.bad_escape++;
                d->discard = true;
            }
            if (d->synced) {
                end_frame(d);
            }
            d->synced = true;
            continue;
        }
        if (!d->synced || d->discard) {
            continue;
        }
        if (d->esc) {
            d->esc = false;
            if (b == KISS_TFEND) {
                put(d, KISS_FEND);
            } else if (b == KISS_TFESC) {
                put(d, KISS_FESC);
            } else {
                d->stats.bad_escape++;
                d->discard = true;
            }
        } else if (b == KISS_FESC) {
            d->esc = true;
        } else {
            put(d, b);
        }
    }
}

size_t kiss_encode_cmd(uint8_t cmd, const uint8_t *data, size_t len, uint8_t *out, size_t out_max)
{
    size_t n = 0;
    if (out_max < 3u) {
        return 0;
    }
    out[n++] = KISS_FEND;
    out[n++] = cmd;
    for (size_t i = 0; i < len; i++) {
        uint8_t b = data[i];
        if (b == KISS_FEND || b == KISS_FESC) {
            if (n + 2u >= out_max) {
                return 0;
            }
            out[n++] = KISS_FESC;
            out[n++] = (b == KISS_FEND) ? KISS_TFEND : KISS_TFESC;
        } else {
            if (n + 1u >= out_max) {
                return 0;
            }
            out[n++] = b;
        }
    }
    out[n++] = KISS_FEND;
    return n;
}

void kiss_dec_resync(kiss_dec_t *d)
{
    d->synced = false;
    d->len = 0;
    d->esc = false;
    d->discard = false;
}

size_t kiss_encode(uint8_t port, const uint8_t *data, size_t len, uint8_t *out, size_t out_max)
{
    return kiss_encode_cmd((uint8_t)((port << 4) | KISS_CMD_DATA), data, len, out, out_max);
}
