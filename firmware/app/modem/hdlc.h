/* HDLC framing for AX.25: bit-level receiver and frame encoder (HAL-free). */
#ifndef HDLC_H
#define HDLC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define HDLC_MAX_FRAME 340u /* bytes including FCS */
#define HDLC_MIN_FRAME 17u  /* bytes including FCS */
#define HDLC_FLAG 0x7Eu

/* Called when a closing flag ends a frame. len excludes the FCS; the pointer is
 * valid only during the call. */
typedef void (*hdlc_frame_cb)(void *ctx, const uint8_t *frame, size_t len, bool fcs_ok);

typedef struct {
    uint8_t buf[HDLC_MAX_FRAME];
    size_t len;
    uint8_t shreg, byte, bitcount, ones;
    bool in_frame;
    uint16_t crc; /* running CRC of buf[0..len): the closing flag only compares it */
    hdlc_frame_cb cb;
    void *ctx;
} hdlc_rx_t;

void hdlc_rx_init(hdlc_rx_t *rx, hdlc_frame_cb cb, void *ctx);

/* Feed one NRZI-decoded bit (0 or 1), in air order. */
void hdlc_rx_bit(hdlc_rx_t *rx, int bit);

/* Upper bound of encoded bits for a len-byte frame with fb/fa flags before/after. */
#define HDLC_TX_MAX_BITS(len, fb, fa) ((((len) + 2u) * 8u * 6u) / 5u + 1u + ((fb) + (fa)) * 8u)

/* Encode flags, bit-stuffed frame + FCS (low byte first), flags. At least one flag
 * is emitted on each side. Bits are packed LSB-first into out. Returns the bit
 * count, or 0 if out_bits_max would be exceeded. */
size_t hdlc_tx_encode(const uint8_t *frame, size_t len, unsigned flags_before,
                      unsigned flags_after, uint8_t *out, size_t out_bits_max);

/* Streaming encoder: same bits as hdlc_tx_encode, produced in chunks. Fields are private. */
typedef struct {
    const uint8_t *frame;
    size_t len, pos;
    uint16_t fcs; /* running CRC, before the final XOR */
    unsigned flags_before, flags_after;
    uint8_t phase, ones;
} hdlc_tx_stream_t;

#define HDLC_TX_STREAM_MIN_BITS 16u /* out_bits_max must be at least this */

/* The frame buffer must stay valid until hdlc_tx_stream_frame_done(). Flags are
 * clamped to at least one on each side. */
void hdlc_tx_stream_begin(hdlc_tx_stream_t *s, const uint8_t *frame, size_t len,
                          unsigned flags_before, unsigned flags_after);

/* Next chunk of bits, packed LSB-first from out[0] bit 0; only whole flags/bytes that
 * fit (a stuffed byte may take 10 bits). Returns bits written; 0 = stream finished. */
size_t hdlc_tx_stream_next(hdlc_tx_stream_t *s, uint8_t *out, size_t out_bits_max);

/* True once the last frame/FCS byte has been encoded (only closing flags may remain):
 * the caller may release the frame buffer. */
bool hdlc_tx_stream_frame_done(const hdlc_tx_stream_t *s);

static inline int hdlc_bit_at(const uint8_t *bits, size_t i)
{
    return (bits[i >> 3] >> (i & 7)) & 1;
}

#endif /* HDLC_H */
