/* HDLC framing for AX.25: bit-level receiver and frame encoder. */
#include "hdlc.h"
#include "crc16.h"

static void reset_frame(hdlc_rx_t *rx)
{
    rx->len = 0;
    rx->byte = 0;
    rx->bitcount = 0;
    rx->ones = 0;
    rx->crc = CRC16_INIT;
}

void hdlc_rx_init(hdlc_rx_t *rx, hdlc_frame_cb cb, void *ctx)
{
    rx->shreg = 0;
    rx->in_frame = false;
    rx->cb = cb;
    rx->ctx = ctx;
    reset_frame(rx);
}

static void deliver(hdlc_rx_t *rx)
{
    /* The closing flag has already pushed its seven leading bits (0111111) into
     * the frame, so an octet-aligned frame ends with bitcount == 7. */
    if (rx->len < HDLC_MIN_FRAME || rx->bitcount != 7 || rx->cb == NULL) {
        return;
    }
    bool ok = rx->crc == CRC16_RESIDUE; /* over data + FCS, kept up to date byte by byte */
    rx->cb(rx->ctx, rx->buf, rx->len - 2u, ok);
}

void hdlc_rx_bit(hdlc_rx_t *rx, int bit)
{
    rx->shreg = (uint8_t)((rx->shreg >> 1) | (bit ? 0x80u : 0u));

    if (rx->shreg == HDLC_FLAG) {
        if (rx->in_frame) {
            deliver(rx);
        }
        reset_frame(rx);
        rx->in_frame = true;
        return;
    }
    if ((rx->shreg & 0xFEu) == 0xFEu) { /* seven ones: abort */
        rx->in_frame = false;
        reset_frame(rx);
        return;
    }
    if (!rx->in_frame) {
        return;
    }
    if (bit) {
        rx->ones++;
    } else {
        if (rx->ones == 5) { /* stuffed zero */
            rx->ones = 0;
            return;
        }
        rx->ones = 0;
    }

    rx->byte = (uint8_t)((rx->byte >> 1) | (bit ? 0x80u : 0u));
    if (++rx->bitcount == 8) {
        if (rx->len >= HDLC_MAX_FRAME) {
            rx->in_frame = false;
            reset_frame(rx);
            return;
        }
        rx->buf[rx->len++] = rx->byte;
        rx->crc = crc16_byte(rx->crc, rx->byte);
        rx->bitcount = 0;
        rx->byte = 0;
    }
}

enum { TX_FLAGS_BEFORE, TX_DATA, TX_FCS_LO, TX_FCS_HI, TX_FLAGS_AFTER, TX_DONE };

void hdlc_tx_stream_begin(hdlc_tx_stream_t *s, const uint8_t *frame, size_t len,
                          unsigned flags_before, unsigned flags_after)
{
    s->frame = frame;
    s->len = len;
    s->pos = 0;
    s->fcs = CRC16_INIT; /* running CRC; XOR 0xFFFF when the FCS bytes go out */
    s->flags_before = flags_before < 1 ? 1 : flags_before;
    s->flags_after = flags_after < 1 ? 1 : flags_after;
    s->phase = TX_FLAGS_BEFORE;
    s->ones = 0;
}

/* Bits a stuffed byte takes given the current run of ones. */
static unsigned stuffed_bits(uint8_t b, unsigned ones)
{
    unsigned n = 8;
    for (int i = 0; i < 8; i++) {
        if ((b >> i) & 1) {
            if (++ones == 5) {
                n++;
                ones = 0;
            }
        } else {
            ones = 0;
        }
    }
    return n;
}

size_t hdlc_tx_stream_next(hdlc_tx_stream_t *s, uint8_t *out, size_t out_bits_max)
{
    /* Pack bits in a 32-bit shift register (at most 7 + 10 = 17 bits live) and flush whole
     * bytes to out, avoiding per-bit memory RMW and double-scanning except near the end. */
    size_t out_bytes = 0u;
    uint32_t acc = 0u;
    unsigned acc_bits = 0u;
    unsigned ones = s->ones;

    while (s->phase != TX_DONE) {
        size_t n = (out_bytes << 3) + acc_bits;
        if (s->phase == TX_FLAGS_BEFORE || s->phase == TX_FLAGS_AFTER) {
            unsigned *left = s->phase == TX_FLAGS_BEFORE ? &s->flags_before : &s->flags_after;
            if (n + 8u > out_bits_max) {
                break;
            }
            acc |= (uint32_t)HDLC_FLAG << acc_bits;
            acc_bits += 8u;
            out[out_bytes++] = (uint8_t)acc;
            acc >>= 8;
            acc_bits -= 8u;
            ones = 0u;
            if (--*left == 0u) {
                if (s->phase == TX_FLAGS_AFTER) {
                    s->phase = TX_DONE;
                } else {
                    s->phase = s->len == 0u ? TX_FCS_LO : TX_DATA;
                }
            }
            continue;
        }
        uint8_t b = s->phase == TX_DATA ? s->frame[s->pos]
                  : s->phase == TX_FCS_LO ? (uint8_t)(~s->fcs & 0xFFu) : (uint8_t)((uint16_t)~s->fcs >> 8);
        /* A stuffed byte is at most 10 bits: skip stuffed_bits() unless near the chunk end. */
        if (n + 10u > out_bits_max && n + stuffed_bits(b, ones) > out_bits_max) {
            break;
        }
        for (int i = 0; i < 8; i++) {
            uint32_t bit = ((uint32_t)b >> i) & 1u;
            acc |= bit << acc_bits++;
            if (bit) {
                if (++ones == 5u) {
                    acc_bits++; /* stuffed 0: upper bits of acc are already 0 */
                    ones = 0u;
                }
            } else {
                ones = 0u;
            }
        }
        while (acc_bits >= 8u) {
            out[out_bytes++] = (uint8_t)acc;
            acc >>= 8;
            acc_bits -= 8u;
        }
        if (s->phase == TX_DATA) {
            s->fcs = crc16_byte(s->fcs, b);
            if (++s->pos == s->len) {
                s->phase = TX_FCS_LO;
            }
        } else {
            s->phase++;
        }
    }
    if (acc_bits > 0u) {
        out[out_bytes] = (uint8_t)acc;
    }
    s->ones = (uint8_t)ones;
    return (out_bytes << 3) + acc_bits;
}

bool hdlc_tx_stream_frame_done(const hdlc_tx_stream_t *s)
{
    return s->phase >= TX_FLAGS_AFTER;
}

size_t hdlc_tx_encode(const uint8_t *frame, size_t len, unsigned flags_before,
                      unsigned flags_after, uint8_t *out, size_t out_bits_max)
{
    hdlc_tx_stream_t s;
    hdlc_tx_stream_begin(&s, frame, len, flags_before, flags_after);
    size_t n = hdlc_tx_stream_next(&s, out, out_bits_max);
    return s.phase == TX_DONE ? n : 0;
}
