/*
 * FX.25 forward error correction framing (HAL-free, zero heap).
 *
 * Wraps a standard bit-stuffed AX.25 HDLC frame (with 0x7E opening/closing flags
 * and padding flags) in a shortened Reed-Solomon RS(N, K) codeword preceded by a
 * 64-bit correlation tag. Uses rs.{h,c} for GF(2^8) encoding/decoding.
 */
#ifndef FX25_H
#define FX25_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "rs.h"

#define FX25_TAG_BITS     64u
#define FX25_TAG_BYTES    8u
#define FX25_TAG_COUNT    11u
#define FX25_MAX_TX_BYTES (FX25_TAG_BYTES + RS_MAX_N)
#define FX25_TAG_MAX_ERR  6u /* max Hamming bit errors accepted on a 64-bit tag */

typedef enum {
    FX25_MODE_OFF = 0,
    FX25_MODE_16 = 1,
    FX25_MODE_32 = 2,
    FX25_MODE_64 = 3,
    FX25_MODE_AUTO = 4
} fx25_mode_t;

typedef struct {
    uint64_t tag;
    uint8_t n;
    uint8_t k;
    uint8_t nroots;
} fx25_tag_t;

/* Called when a matched tag finishes collecting N bytes and runs RS decode.
 * On RS success: data points to K corrected data bytes, err_bytes >= 0.
 * On RS failure: data == NULL, k == 0, err_bytes == -1. */
typedef void (*fx25_cw_cb)(void *ctx, const uint8_t *data, size_t k, int err_bytes);

/* Optional raw handoff callback: when set, fx25_rx_bit() skips rs_decode() and delivers
 * the raw N-byte codeword so a lower-priority task can decode RS without stalling 1 ms DSP. */
typedef void (*fx25_raw_cb)(void *ctx, const uint8_t *cw, uint8_t n, uint8_t k, uint8_t nroots);

typedef struct {
    uint64_t shreg;
    uint8_t buf[RS_MAX_N];
    uint16_t nbits;
    uint16_t target_bits;
    uint8_t tag_idx;
    bool active;
    fx25_cw_cb cb;
    void *ctx;
    fx25_raw_cb raw_cb;
    void *raw_ctx;
} fx25_rx_t;

/* Return the table of 11 standard FX.25 correlation tags (sets *count if non-NULL). */
const fx25_tag_t *fx25_tags(size_t *count);

void fx25_rx_init(fx25_rx_t *rx, fx25_cw_cb cb, void *ctx);

/* Clear tag/codeword capture state while preserving callbacks and contexts. */
void fx25_rx_reset(fx25_rx_t *rx);

/* Optional raw codeword handoff callback (NULL = decode synchronously via rs_decode). */
void fx25_rx_set_raw_cb(fx25_rx_t *rx, fx25_raw_cb cb, void *ctx);

/* Feed one NRZI-decoded bit (LSB-first air order). Uses caller-supplied RS scratchpad. */
void fx25_rx_bit(fx25_rx_t *rx, int bit, rs_scratch_t *scratch);

/* Bit-stuff AX.25 frame (without FCS) + flags + pad + RS parity + 64-bit tag into out.
 * Returns total bytes written (8 + N, LSB-first air order), or 0 if mode is OFF or the
 * stuffed frame exceeds the selected mode's maximum K (caller falls back to plain AX.25). */
size_t fx25_tx_encode(fx25_mode_t mode, const uint8_t *frame, size_t len,
                      uint8_t out[FX25_MAX_TX_BYTES]);

#endif /* FX25_H */
