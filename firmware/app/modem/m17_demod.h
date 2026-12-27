/*
 * M17 Packet Mode 4FSK baseband demodulator (48 kHz, 4800 sym/s = 10 sps, HAL-free).
 *
 * Pipeline: 81-tap symmetric RRC matched filter -> least-squares syncword detector (auto-polarity,
 * amplitude, DC offset) -> symbol sampling with per-frame re-sync -> soft-bit slicer ->
 * incremental Viterbi (32 steps / 1 ms block) -> packet reassembler -> AX.25 bridge callback.
 */
#ifndef M17_DEMOD_H
#define M17_DEMOD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "m17_bridge.h"
#include "m17_fec.h"

#define M17_RRC_TAPS     81u
#define M17_RRC_HALF     41u
#define M17_SYNC_RING    80u /* 8 symbols x 10 samples/symbol */
#define M17_VIT_STEPS_MS 32u /* ceil(244 / 32) = 8 ms per frame (32 ms margin before next) */

typedef void (*m17_frame_cb_t)(void *ctx, const uint8_t *ax25, size_t len, bool ok);
typedef void (*m17_dcd_cb_t)(void *ctx, bool on);

typedef struct {
    m17_frame_cb_t frame_cb;
    m17_dcd_cb_t dcd_cb;
    void *cb_ctx;
    uint8_t can;

    /* 81-tap symmetric RRC matched filter ring buffer. */
    int16_t fir_buf[M17_RRC_TAPS];
    uint8_t fir_pos;

    /* Rolling 80-sample matched-filter output ring for syncword correlation. */
    int16_t sync_buf[M17_SYNC_RING];
    uint8_t sync_pos;

    /* Receiver state machine. */
    uint8_t state; /* SEARCH_LSF, COLLECT_LSF, SEARCH_PKT, COLLECT_PKT */
    bool dcd;

    /* Sync peak tracker (peak-picks exact sample within +-2 around threshold crossing). */
    bool peak_armed;
    uint8_t peak_age;
    float peak_r2;
    float peak_a;
    float peak_b;

    /* Active frame symbol sampler. */
    float gain_a;     /* signed symbol unit scale (negative = inverted polarity) */
    float lsf_gain_a; /* signed scale locked at LSF (polarity reference for PKT frames) */
    float lsf_r2;     /* syncword r^2 of current tentative LSF */
    float dc_b;       /* DC offset at matched filter output */
    uint8_t sps_cnt; /* countdown to next payload symbol */
    uint16_t sym_idx;
    uint8_t soft_cur[M17_FRAME_BITS];

    /* Per-packet search timeout (samples since entering SEARCH_PKT). */
    uint32_t pkt_wait;

    /* Incremental Viterbi decoder (runs concurrently while next 40 ms frame arrives). */
    m17_viterbi_t vit;

    /* Active LSF and packet reassembly buffer. */
    m17_lsf_t lsf;
    bool lsf_valid;
    uint8_t pkt_buf[M17_PKT_MAX_BYTES];
    uint16_t pkt_len;
    uint8_t expect_fn;
} m17_demod_t;

void m17_demod_init(m17_demod_t *d, m17_frame_cb_t frame_cb, m17_dcd_cb_t dcd_cb, void *ctx);
void m17_demod_set_can(m17_demod_t *d, uint8_t can);
void m17_demod_process(m17_demod_t *d, const int16_t *in, size_t n);
bool m17_demod_dcd(const m17_demod_t *d);

#endif /* M17_DEMOD_H */
