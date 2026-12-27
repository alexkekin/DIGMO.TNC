/*
 * M17 Packet Mode 4FSK baseband modulator (48 kHz, 4800 sym/s = 10 samples/symbol, HAL-free).
 * Streams PREAMBLE -> LSF -> PKT[0..N-1] -> EOT through a polyphase RRC filter (alpha=0.5, span=8).
 */
#ifndef M17_MOD_H
#define M17_MOD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "m17_bridge.h"
#include "m17_fec.h"

#define M17_RRC_POLY_LEN 9u  /* ceil(81 / 10) taps per polyphase branch */

typedef struct {
    m17_lsf_t lsf;
    uint8_t pkt[M17_TX_PKT_MAX];
    size_t pkt_len;
    size_t pkt_off;
    uint8_t pkt_fn;
    int8_t frame_syms[M17_SYM_FRAME];
    uint16_t sym_idx;
    uint16_t sym_len;
    uint16_t pream_syms; /* >= 192 symbols, extended for TXDELAY > 40 ms */
    int8_t hist[M17_RRC_POLY_LEN];
    uint8_t phase; /* 0..9 sample within current symbol */
    uint8_t stage; /* idle, preamble, lsf, pkt, eot, flush, tone */
    uint8_t can;
    bool tx_invert;
    uint8_t tone_mode; /* 1 = +3, 2 = -3, 3 = +-3 alternating */
    uint8_t tone_flip;
    int32_t gain_scale; /* per-unit symbol amplitude (nominal 5000 -> +-15000 for +-3) */
} m17_mod_t;

void m17_mod_init(m17_mod_t *m);
void m17_mod_set_cfg(m17_mod_t *m, uint8_t can, bool tx_invert);
void m17_mod_set_gain(m17_mod_t *m, uint8_t output_gain);
void m17_mod_set_amplitude(m17_mod_t *m, float peak_amp);

/* Start modulating an AX.25 frame as an M17 Packet transmission (Protocol ID 0x01).
 * txdelay_ms extends the leading +3/-3 preamble beyond the minimum 40 ms (192 symbols). */
bool m17_mod_start_ax25(m17_mod_t *m, const uint8_t *ax25, size_t len, uint32_t txdelay_ms);

/* Start a continuous calibration tone: 1 = +3, 2 = -3, 3 = alternating +3/-3 (2400 Hz). */
void m17_mod_start_tone(m17_mod_t *m, uint8_t tone_mode);

/* Stop immediately and clear filter state. */
void m17_mod_stop(m17_mod_t *m);

/* Produce up to n samples at 48 kHz. Returns number of samples written (< n when finished). */
size_t m17_mod_fill(m17_mod_t *m, int16_t *out, size_t n);

bool m17_mod_busy(const m17_mod_t *m);

#endif /* M17_MOD_H */
