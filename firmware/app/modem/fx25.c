/*
 * FX.25 correlation tags, RX bit-level scanner, and TX encoder.
 */
#include "fx25.h"

#include "crc16.h"
#include "hdlc.h"

#include <string.h>

/* Standard 11 FX.25 v0.1 alpha correlation tags (LSB-first air order). */
static const fx25_tag_t g_tags[FX25_TAG_COUNT] = {
    { 0xB74DB7DF8A532F3EULL, 255u, 239u, 16u }, /* 0x01: RS(255, 239) */
    { 0x26FF60A600CC8FDEULL, 144u, 128u, 16u }, /* 0x02: RS(144, 128) */
    { 0xC7DC0508F3D9B09EULL,  80u,  64u, 16u }, /* 0x03: RS(80, 64)   */
    { 0x8F056EB4369660EEULL,  48u,  32u, 16u }, /* 0x04: RS(48, 32)   */
    { 0x6E260B1AC5835FAEULL, 255u, 223u, 32u }, /* 0x05: RS(255, 223) */
    { 0xFF94DC634F1CFF4EULL, 160u, 128u, 32u }, /* 0x06: RS(160, 128) */
    { 0x1EB7B9CDBC09C00EULL,  96u,  64u, 32u }, /* 0x07: RS(96, 64)   */
    { 0xDBF869BD2DBB1776ULL,  64u,  32u, 32u }, /* 0x08: RS(64, 32)   */
    { 0x3ADB0C13DEAE2836ULL, 255u, 191u, 64u }, /* 0x09: RS(255, 191) */
    { 0xAB69DB6A543188D6ULL, 192u, 128u, 64u }, /* 0x0A: RS(192, 128) */
    { 0x4A4ABEC4A724B796ULL, 128u,  64u, 64u }, /* 0x0B: RS(128, 64)  */
};

const fx25_tag_t *fx25_tags(size_t *count)
{
    if (count != NULL) {
        *count = FX25_TAG_COUNT;
    }
    return g_tags;
}

static inline unsigned popcount64(uint64_t x)
{
    return (unsigned)__builtin_popcountll(x);
}

void fx25_rx_init(fx25_rx_t *rx, fx25_cw_cb cb, void *ctx)
{
    memset(rx, 0, sizeof *rx);
    rx->cb = cb;
    rx->ctx = ctx;
}

void fx25_rx_reset(fx25_rx_t *rx)
{
    fx25_cw_cb cb = rx->cb;
    void *ctx = rx->ctx;
    fx25_raw_cb raw_cb = rx->raw_cb;
    void *raw_ctx = rx->raw_ctx;
    memset(rx, 0, sizeof *rx);
    rx->cb = cb;
    rx->ctx = ctx;
    rx->raw_cb = raw_cb;
    rx->raw_ctx = raw_ctx;
}

void fx25_rx_set_raw_cb(fx25_rx_t *rx, fx25_raw_cb cb, void *ctx)
{
    rx->raw_cb = cb;
    rx->raw_ctx = ctx;
}

void fx25_rx_bit(fx25_rx_t *rx, int bit, rs_scratch_t *scratch)
{
    uint64_t b = (uint64_t)(bit & 1);
    rx->shreg = (rx->shreg >> 1) | (b << 63);

    if (!rx->active) {
        unsigned best_d = FX25_TAG_MAX_ERR + 1u;
        uint8_t best_i = 0u;
        for (uint8_t i = 0u; i < FX25_TAG_COUNT; i++) {
            unsigned d = popcount64(rx->shreg ^ g_tags[i].tag);
            if (d < best_d) {
                best_d = d;
                best_i = i;
            }
        }
        if (best_d <= FX25_TAG_MAX_ERR) {
            rx->active = true;
            rx->tag_idx = best_i;
            rx->nbits = 0u;
            rx->target_bits = (uint16_t)((unsigned)g_tags[best_i].n * 8u);
            memset(rx->buf, 0, g_tags[best_i].n);
        }
        return;
    }

    if (b != 0u) {
        rx->buf[rx->nbits >> 3] |= (uint8_t)(1u << (rx->nbits & 7u));
    }
    rx->nbits++;

    if (rx->nbits >= rx->target_bits) {
        const fx25_tag_t *tag = &g_tags[rx->tag_idx];
        rx->active = false;
        rx->nbits = 0u;
        rx->shreg = 0u;
        if (rx->raw_cb != NULL) {
            rx->raw_cb(rx->raw_ctx, rx->buf, tag->n, tag->k, tag->nroots);
            return;
        }
        int errs = rs_decode(rx->buf, tag->n, tag->nroots, scratch);
        if (rx->cb != NULL) {
            if (errs >= 0) {
                rx->cb(rx->ctx, rx->buf, tag->k, errs);
            } else {
                rx->cb(rx->ctx, NULL, 0u, -1);
            }
        }
    }
}

/* Pack one bit LSB-first into data[0..max_bytes-1]. Returns false on overflow. */
static inline bool put_bit(uint8_t *data, size_t max_bits, size_t *pos, int bit)
{
    if (*pos >= max_bits) {
        return false;
    }
    if (bit != 0) {
        data[*pos >> 3] |= (uint8_t)(1u << (*pos & 7u));
    }
    (*pos)++;
    return true;
}

static bool put_raw_byte(uint8_t *data, size_t max_bits, size_t *pos, uint8_t v)
{
    for (unsigned b = 0u; b < 8u; b++) {
        if (!put_bit(data, max_bits, pos, (v >> b) & 1u)) {
            return false;
        }
    }
    return true;
}

static bool put_stuffed_byte(uint8_t *data, size_t max_bits, size_t *pos, uint8_t v, unsigned *ones)
{
    for (unsigned b = 0u; b < 8u; b++) {
        int bit = (v >> b) & 1u;
        if (!put_bit(data, max_bits, pos, bit)) {
            return false;
        }
        if (bit != 0) {
            (*ones)++;
            if (*ones == 5u) {
                if (!put_bit(data, max_bits, pos, 0)) {
                    return false;
                }
                *ones = 0u;
            }
        } else {
            *ones = 0u;
        }
    }
    return true;
}

static const fx25_tag_t *pick_tag(fx25_mode_t mode, size_t needed_bytes)
{
    if (mode == FX25_MODE_16) {
        static const uint8_t order[] = { 3u, 2u, 1u, 0u }; /* K = 32, 64, 128, 239 */
        for (size_t i = 0; i < sizeof order; i++) {
            if (g_tags[order[i]].k >= needed_bytes) {
                return &g_tags[order[i]];
            }
        }
        return NULL;
    }
    if (mode == FX25_MODE_32) {
        static const uint8_t order[] = { 7u, 6u, 5u, 4u }; /* K = 32, 64, 128, 223 */
        for (size_t i = 0; i < sizeof order; i++) {
            if (g_tags[order[i]].k >= needed_bytes) {
                return &g_tags[order[i]];
            }
        }
        return NULL;
    }
    if (mode == FX25_MODE_64) {
        static const uint8_t order[] = { 10u, 9u, 8u }; /* K = 64, 128, 191 */
        for (size_t i = 0; i < sizeof order; i++) {
            if (g_tags[order[i]].k >= needed_bytes) {
                return &g_tags[order[i]];
            }
        }
        return NULL;
    }
    if (mode == FX25_MODE_AUTO) {
        /* Dire Wolf style: 32 check bytes up to 223 B, 16 check bytes up to 239 B. */
        static const uint8_t order[] = { 7u, 6u, 5u, 4u, 0u }; /* K = 32, 64, 128, 223, 239 */
        for (size_t i = 0; i < sizeof order; i++) {
            if (g_tags[order[i]].k >= needed_bytes) {
                return &g_tags[order[i]];
            }
        }
        return NULL;
    }
    return NULL;
}

size_t fx25_tx_encode(fx25_mode_t mode, const uint8_t *frame, size_t len,
                      uint8_t out[FX25_MAX_TX_BYTES])
{
    if (mode == FX25_MODE_OFF || frame == NULL || len == 0u || out == NULL) {
        return 0u;
    }
    /* Maximum data capacity across all FX.25 tags is 239 bytes. */
    uint8_t *data = out + FX25_TAG_BYTES;
    memset(data, 0, RS_MAX_N);
    const size_t max_k = 239u;
    const size_t max_bits = max_k * 8u;
    size_t pos = 0u;
    unsigned ones = 0u;

    if (!put_raw_byte(data, max_bits, &pos, HDLC_FLAG)) {
        return 0u;
    }
    for (size_t i = 0; i < len; i++) {
        if (!put_stuffed_byte(data, max_bits, &pos, frame[i], &ones)) {
            return 0u;
        }
    }
    uint16_t fcs = crc16_fcs(frame, len);
    if (!put_stuffed_byte(data, max_bits, &pos, (uint8_t)(fcs & 0xFFu), &ones) ||
        !put_stuffed_byte(data, max_bits, &pos, (uint8_t)(fcs >> 8), &ones)) {
        return 0u;
    }
    if (!put_raw_byte(data, max_bits, &pos, HDLC_FLAG)) {
        return 0u;
    }

    size_t used_bytes = (pos + 7u) >> 3;
    const fx25_tag_t *tag = pick_tag(mode, used_bytes);
    if (tag == NULL) {
        return 0u;
    }

    /* Pad remaining bits/bytes up to tag->k with repeating 0x7E flags. */
    size_t k_bits = (size_t)tag->k * 8u;
    unsigned flag_bit = 0u;
    while (pos < k_bits) {
        (void)put_bit(data, k_bits, &pos, (HDLC_FLAG >> flag_bit) & 1u);
        flag_bit = (flag_bit + 1u) & 7u;
    }

    /* Write 64-bit correlation tag little-endian (LSB-first air order). */
    for (unsigned i = 0u; i < FX25_TAG_BYTES; i++) {
        out[i] = (uint8_t)(tag->tag >> (8u * i));
    }

    /* Compute systematic RS parity bytes directly after data[0..k-1]. */
    rs_encode(data, tag->k, tag->nroots, data + tag->k);
    return FX25_TAG_BYTES + (size_t)tag->n;
}
