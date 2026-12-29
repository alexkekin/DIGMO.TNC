/*
 * Reed-Solomon codec over GF(2^8) for FX.25 (HAL-free, zero heap).
 *
 * Parameters (FX.25 / CCSDS): primitive polynomial x^8 + x^4 + x^3 + x^2 + 1 (0x11D),
 * first consecutive root FCR = 1, primitive element prim = 1. Supports nroots in
 * {16, 32, 64} and shortened block lengths n = k + nroots <= 255.
 */
#ifndef RS_H
#define RS_H

#include <stddef.h>
#include <stdint.h>

#define RS_MAX_N      255u
#define RS_MAX_NROOTS 64u

/* Caller-owned decoder workspace (kept off the RTOS task stack). */
typedef struct {
    uint8_t syn[RS_MAX_NROOTS];
    uint8_t lambda[RS_MAX_NROOTS + 1u];
    uint8_t b[RS_MAX_NROOTS + 1u];
    uint8_t t[RS_MAX_NROOTS + 1u];
    uint8_t omega[RS_MAX_NROOTS + 1u];
    uint8_t err_pos[RS_MAX_NROOTS];
    uint8_t err_mag[RS_MAX_NROOTS];
} rs_scratch_t;

/* Compute nroots systematic parity bytes for data[0..k-1] into parity[0..nroots-1].
 * Caller must ensure nroots is 16, 32, or 64 and k + nroots <= RS_MAX_N. */
void rs_encode(const uint8_t *data, size_t k, size_t nroots, uint8_t *parity);

/* Decode cw[0..n-1] (data[0..n-nroots-1] followed by parity[0..nroots-1]) in place.
 * Returns the number of corrected error bytes (0..nroots/2), or -1 if uncorrectable
 * or arguments are invalid. On -1, cw is left unmodified. */
int rs_decode(uint8_t *cw, size_t n, size_t nroots, rs_scratch_t *scratch);

#endif /* RS_H */
