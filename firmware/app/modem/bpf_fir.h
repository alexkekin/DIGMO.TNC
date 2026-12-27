/* Linear-phase band-pass FIR (Hamming-windowed sinc) for the 1200-baud input of modem_rx.
 *
 * Coefficients are computed at init from fs (double precision, init only); the length is given
 * in bits of the baud rate (bpf_fir_taps), so the same filter results at 44.1 and 48 kHz.
 * Per sample: int16 in, integer multiply-accumulate, int16 out with rounding and saturation.
 * The taps are int16 scaled by 2^shift (the largest tap uses the int16 range). The filter is
 * symmetric and computed folded (2026-12-11): each mirror pair of samples is added and halved
 * per int16 lane (SHADD16), and two such pair sums meet two taps in one dual 16x16
 * multiply-accumulate (SMLALD/SMLALDX on Cortex-M4); the sum is doubled and the centre tap
 * added. The same arithmetic runs in C elsewhere, so the PC tests and the benchmark see exactly
 * what the board computes. The 64-bit accumulator cannot overflow. Halving is exact for an even
 * pair sum, which board input always gives (ADC samples are multiples of 16): there the output
 * equals the plain dot product over all N taps. On odd input an odd pair sum loses its lowest
 * bit. The history is int16 and double-length (each sample is written twice, N apart), so the
 * window is always contiguous and the MAC loop has no wrap. sizeof(bpf_fir_t) is 1746 bytes (static assert in
 * bpf_fir.c). The float version (2026-12-03) cost ~15 cycles per tap pair on the board. */
#ifndef BPF_FIR_H
#define BPF_FIR_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Precomputed 48 kHz / 5-bit (201 taps) / 800-2600 Hz half-table (taps 0..100 + pad = 102
 * int16 in flash). Built with BPF_FIR_FIXED_48K on the firmware (where fs is fixed at 48 kHz):
 * saves ~930 B RAM (no coef[] in RAM, hist sized for 201 not 289) and ~5-6 KB flash (no double
 * sin/cos in libm). PC builds keep dynamic init for arbitrary fs and verify this table in tests. */
#define BPF_FIR_48K_TAPS  201u
#define BPF_FIR_48K_HALF  101u
#define BPF_FIR_48K_SHIFT 18u

extern const int16_t bpf_fir_48k_coef[BPF_FIR_48K_HALF + 1u];

#ifdef BPF_FIR_FIXED_48K
#define BPF_FIR_MAX_TAPS BPF_FIR_48K_TAPS

typedef struct {
    _Alignas(4) int16_t hist[2u * BPF_FIR_MAX_TAPS]; /* hist[k] == hist[k + N] for k < N */
    const int16_t *coef;                             /* flash half-table (4-byte aligned) */
    uint16_t ntaps, pos;                             /* pos: where the next sample is written */
    uint8_t shift;                                   /* output = round(sum(coef * x) / 2^shift) */
} bpf_fir_t;
#else
#define BPF_FIR_MAX_TAPS 289u /* 6 bits at 57.6 kHz */

typedef struct {
    /* both 4-byte aligned (coef is 580 bytes): bpf_fir_block reads them as int16 pairs */
    _Alignas(4) int16_t coef[BPF_FIR_MAX_TAPS + 1u]; /* taps 0..N-1 (symmetric) * 2^shift; coef[N] = 0 (unused) */
    int16_t hist[2u * BPF_FIR_MAX_TAPS]; /* hist[k] == hist[k + N] for k < N */
    uint16_t ntaps, pos;                 /* pos: where the next sample is written */
    uint8_t shift;                       /* output = round(sum(coef * x) / 2^shift), exact for even input */
} bpf_fir_t;
#endif

/* 2 * floor(L / 2) + 1 with L = bits * fs / baud, at least 3 (odd, never above L + 1). */
unsigned bpf_fir_taps(float fs, float baud, float bits);

/* ntaps odd 3..BPF_FIR_MAX_TAPS, 0 < lo_hz < hi_hz < fs/2; gain exactly 1.0 at
 * (lo_hz + hi_hz) / 2. Returns false on bad arguments (f left unusable). */
bool bpf_fir_init(bpf_fir_t *f, float fs, unsigned ntaps, float lo_hz, float hi_hz);

/* Clears the history only. */
void bpf_fir_reset(bpf_fir_t *f);

/* Filters one sample; the output saturates to int16. */
int16_t bpf_fir_sample(bpf_fir_t *f, int16_t x);

/* Filters m samples, x -> y (may not overlap); exactly m bpf_fir_sample() calls. Two outputs per
 * pass over the taps share the history loads, which are all aligned (one of the two windows
 * starts on an even index, the other is formed from the same words): the board cost of
 * bpf_fir_sample alone was ~8.6 cycles per tap pair, mostly unaligned loads. */
void bpf_fir_block(bpf_fir_t *f, const int16_t *x, int16_t *y, size_t m);

#endif /* BPF_FIR_H */
