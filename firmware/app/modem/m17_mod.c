/* M17 Packet Mode 4FSK RRC baseband modulator (48 kHz, 10 sps). */
#include "m17_mod.h"

#include <math.h>
#include <string.h>

enum {
    M17_TX_IDLE = 0,
    M17_TX_PREAM,
    M17_TX_LSF,
    M17_TX_PKT,
    M17_TX_EOT,
    M17_TX_FLUSH,
    M17_TX_TONE
};

/* Polyphase RRC filter taps (alpha=0.5, span=8, sps=10), scaled by sqrt(10) * 16384 (Q14)
 * so steady symbol s produces DC output s * 16384. Derived directly from M17 rrc_taps_10. */
static const int16_t m17_rrc_tx_q14[M17_SPS][M17_RRC_POLY_LEN] = {
    /* phase 0 */
    { -166, 50, 695, -1739, 18624, -1739, 695, 50, -166 },
    /* phase 1 */
    { -152, -91, 660, -441, 18181, -2453, 582, 171, 0 },
    /* phase 2 */
    { -101, -220, 438, 1435, 16893, -2641, 374, 250, 0 },
    /* phase 3 */
    { -18, -305, 23, 3817, 14882, -2409, 132, 275, 0 },
    /* phase 4 */
    { 80, -319, -556, 6564, 12335, -1891, -88, 247, 0 },
    /* phase 5 */
    { 176, -246, -1229, 9481, 9481, -1229, -246, 176, 0 },
    /* phase 6 */
    { 247, -88, -1891, 12335, 6564, -556, -319, 80, 0 },
    /* phase 7 */
    { 275, 132, -2409, 14882, 3817, 23, -305, -18, 0 },
    /* phase 8 */
    { 250, 374, -2641, 16893, 1435, 438, -220, -101, 0 },
    /* phase 9 */
    { 171, 582, -2453, 18181, -441, 660, -91, -152, 0 }
};

void m17_mod_init(m17_mod_t *m)
{
    uint8_t can = m->can;
    bool inv = m->tx_invert;
    memset(m, 0, sizeof *m);
    m->can = can & 0x0Fu;
    m->tx_invert = inv;
    m->gain_scale = 5000; /* +-3 steady -> +-15000 */
}

void m17_mod_set_cfg(m17_mod_t *m, uint8_t can, bool tx_invert)
{
    m->can = can & 0x0Fu;
    m->tx_invert = tx_invert;
}

void m17_mod_set_amplitude(m17_mod_t *m, float peak_amp)
{
    /* peak_amp (nominal 16000 at output_gain=255) -> +-3 steady symbol = 15000 (5000/unit). */
    float unit = peak_amp * (15000.0f / (3.0f * 16000.0f));
    int32_t s = (int32_t)(unit + 0.5f);
    if (s < 1) {
        s = 1;
    }
    m->gain_scale = s;
}

void m17_mod_set_gain(m17_mod_t *m, uint8_t output_gain)
{
    float scale = 5000.0f * powf(10.0f, -0.005f * (float)(255u - output_gain));
    int32_t s = (int32_t)(scale + 0.5f);
    if (s < 1) {
        s = 1;
    }
    m->gain_scale = s;
}

static void load_next_pkt_frame(m17_mod_t *m)
{
    uint8_t chunk[M17_PKT_CHUNK];
    memset(chunk, 0, sizeof chunk);
    size_t rem = m->pkt_len - m->pkt_off;
    bool eof = rem <= M17_PKT_CHUNK;
    size_t take = eof ? rem : M17_PKT_CHUNK;
    memcpy(chunk, &m->pkt[m->pkt_off], take);
    m->pkt_off += take;
    uint8_t fn = eof ? (uint8_t)take : m->pkt_fn++;
    m17_encode_pkt_symbols(m->frame_syms, chunk, eof, fn);
    m->sym_idx = 0u;
    m->sym_len = M17_SYM_FRAME;
}

bool m17_mod_start_ax25(m17_mod_t *m, const uint8_t *ax25, size_t len, uint32_t txdelay_ms)
{
    size_t plen = m17_bridge_encode_ax25(ax25, len, m->can, &m->lsf, m->pkt, sizeof m->pkt);
    if (plen == 0u) {
        return false;
    }
    m->pkt_len = plen;
    m->pkt_off = 0u;
    m->pkt_fn = 0u;
    /* At 4800 sym/s, 1 ms = 4.8 symbols. Round up to an even number, minimum 192 (40 ms). */
    uint32_t syms = (txdelay_ms * 48u + 9u) / 10u;
    if (syms < M17_SYM_FRAME) {
        syms = M17_SYM_FRAME;
    }
    if ((syms & 1u) != 0u) {
        syms++;
    }
    if (syms > 12288u) {
        syms = 12288u; /* cap at 2.56 s */
    }
    m->pream_syms = (uint16_t)syms;
    m->sym_idx = 0u;
    m->sym_len = m->pream_syms;
    memset(m->hist, 0, sizeof m->hist);
    m->phase = 0u;
    m->stage = M17_TX_PREAM;
    return true;
}

void m17_mod_start_tone(m17_mod_t *m, uint8_t tone_mode)
{
    memset(m->hist, 0, sizeof m->hist);
    m->phase = 0u;
    m->tone_mode = tone_mode;
    m->tone_flip = 0u;
    m->stage = M17_TX_TONE;
}

void m17_mod_stop(m17_mod_t *m)
{
    m->stage = M17_TX_IDLE;
    memset(m->hist, 0, sizeof m->hist);
    m->phase = 0u;
}

bool m17_mod_busy(const m17_mod_t *m)
{
    return m->stage != M17_TX_IDLE;
}

/* Pull the next symbol into the shift register; returns false when the transmission ends. */
static bool next_symbol(m17_mod_t *m, int8_t *sym_out)
{
    for (;;) {
        switch (m->stage) {
        case M17_TX_IDLE:
            return false;
        case M17_TX_PREAM:
            if (m->sym_idx < m->sym_len) {
                *sym_out = (m->sym_idx & 1u) ? -3 : +3;
                m->sym_idx++;
                return true;
            }
            m17_encode_lsf_symbols(m->frame_syms, &m->lsf);
            m->sym_idx = 0u;
            m->sym_len = M17_SYM_FRAME;
            m->stage = M17_TX_LSF;
            break;
        case M17_TX_LSF:
            if (m->sym_idx < m->sym_len) {
                *sym_out = m->frame_syms[m->sym_idx++];
                return true;
            }
            load_next_pkt_frame(m);
            m->stage = M17_TX_PKT;
            break;
        case M17_TX_PKT:
            if (m->sym_idx < m->sym_len) {
                *sym_out = m->frame_syms[m->sym_idx++];
                return true;
            }
            if (m->pkt_off < m->pkt_len) {
                load_next_pkt_frame(m);
                break;
            }
            m->sym_idx = 0u;
            m->sym_len = M17_SYM_FRAME;
            m->stage = M17_TX_EOT;
            break;
        case M17_TX_EOT:
            if (m->sym_idx < m->sym_len) {
                *sym_out = m17_eot_syms[m->sym_idx & 7u];
                m->sym_idx++;
                return true;
            }
            m->sym_idx = 0u;
            m->sym_len = M17_RRC_POLY_LEN;
            m->stage = M17_TX_FLUSH;
            break;
        case M17_TX_FLUSH:
            if (m->sym_idx < m->sym_len) {
                *sym_out = 0;
                m->sym_idx++;
                return true;
            }
            m->stage = M17_TX_IDLE;
            return false;
        case M17_TX_TONE:
            if (m->tone_mode == 1u) {
                *sym_out = +3;
            } else if (m->tone_mode == 2u) {
                *sym_out = -3;
            } else {
                *sym_out = m->tone_flip ? -3 : +3;
                m->tone_flip ^= 1u;
            }
            return true;
        default:
            m->stage = M17_TX_IDLE;
            return false;
        }
    }
}

size_t m17_mod_fill(m17_mod_t *m, int16_t *out, size_t n)
{
    size_t written = 0u;
    int32_t scale = m->tx_invert ? -m->gain_scale : m->gain_scale;

    while (written < n && m->stage != M17_TX_IDLE) {
        if (m->phase == 0u) {
            int8_t sym = 0;
            if (!next_symbol(m, &sym)) {
                break;
            }
            memmove(&m->hist[1], &m->hist[0], M17_RRC_POLY_LEN - 1u);
            m->hist[0] = sym;
        }
        const int16_t *taps = m17_rrc_tx_q14[m->phase];
        int32_t acc = 0;
        for (unsigned k = 0; k < M17_RRC_POLY_LEN; k++) {
            acc += (int32_t)m->hist[k] * (int32_t)taps[k];
        }
        int32_t sample = (int32_t)(((int64_t)acc * (int64_t)scale) >> 14);
        if (sample > 32767) {
            sample = 32767;
        } else if (sample < -32768) {
            sample = -32768;
        }
        out[written++] = (int16_t)sample;
        if (++m->phase == M17_SPS) {
            m->phase = 0u;
        }
    }
    return written;
}
