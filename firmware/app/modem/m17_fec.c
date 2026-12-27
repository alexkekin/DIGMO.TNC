/* M17 Packet Mode FEC, CRC-16, Base-40 callsigns, framing, and incremental soft Viterbi. */
#include "m17_fec.h"

#include <string.h>

#define M17_CRC_POLY 0x5935u
#define M17_U40_9    262144000000000ULL /* 40^9 */
#define M17_U40_9_8  268697600000000ULL /* 40^9 + 40^8 */
#define M17_INF_MET  0x0FFFFFFFu

const int8_t m17_symbol_map[4] = { +1, +3, -1, -3 };
const int8_t m17_sync_lsf_syms[M17_SYM_SWD] = { +3, +3, +3, +3, -3, -3, +3, -3 };
const int8_t m17_sync_pkt_syms[M17_SYM_SWD] = { +3, -3, +3, +3, -3, -3, -3, -3 };
const int8_t m17_eot_syms[M17_SYM_SWD] = { +3, +3, +3, +3, +3, +3, -3, +3 };

/* M17 Table B.1 368-bit randomizing sequence (MSB first). */
static const uint8_t m17_rand_seq[46] = {
    0xD6, 0xB5, 0xE2, 0x30, 0x82, 0xFF, 0x84, 0x62, 0xBA, 0x4E, 0x96, 0x90, 0xD8, 0x98, 0xDD, 0x5D,
    0x0C, 0xC8, 0x52, 0x43, 0x91, 0x1D, 0xF8, 0x6E, 0x68, 0x2F, 0x35, 0xDA, 0x14, 0xEA, 0xCD, 0x76,
    0x19, 0x8D, 0xD5, 0x80, 0xD1, 0x33, 0x87, 0x13, 0x57, 0x18, 0x2D, 0x29, 0x78, 0xC3
};

/* P1 puncturing pattern (length 61, 46 ones) for LSF. */
static const uint8_t m17_punct_p1[61] = {
    1, 1, 0, 1, 1, 1, 0, 1, 1, 1, 0, 1, 1, 1, 0, 1, 1, 1, 0, 1, 1,
    1, 0, 1, 1, 1, 0, 1, 1, 1, 0, 1, 1, 1, 0, 1, 1, 1, 0, 1, 1, 1,
    0, 1, 1, 1, 0, 1, 1, 1, 0, 1, 1, 1, 0, 1, 1, 1, 0, 1, 1
};

/* P3 puncturing pattern (length 8, 7 ones) for Packet frames. */
static const uint8_t m17_punct_p3[8] = { 1, 1, 1, 1, 1, 1, 1, 0 };

static const char m17_char_map[41] = " ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-/.";

/* Self-inverse QPP interleaver permutation pi(i) = (45*i + 92*i^2) mod 368. */
static uint16_t interleave_idx(uint16_t i)
{
    return (uint16_t)(((uint32_t)45u * i + (uint32_t)92u * i * i) % M17_FRAME_BITS);
}

static uint8_t rand_bit(uint16_t i)
{
    return (uint8_t)((m17_rand_seq[i >> 3] >> (7u - (i & 7u))) & 1u);
}

uint16_t m17_crc16(const uint8_t *data, size_t len)
{
    uint32_t crc = 0xFFFFu;
    for (size_t i = 0; i < len; i++) {
        crc ^= (uint32_t)data[i] << 8;
        for (unsigned j = 0; j < 8u; j++) {
            crc <<= 1;
            if ((crc & 0x10000u) != 0u) {
                crc = (crc ^ M17_CRC_POLY) & 0xFFFFu;
            }
        }
    }
    return (uint16_t)(crc & 0xFFFFu);
}

static bool is_broadcast_str(const char *s)
{
    static const char all[4] = { '@', 'A', 'L', 'L' };
    for (unsigned i = 0; i < 4u; i++) {
        char c = s[i];
        if (c >= 'a' && c <= 'z') {
            c = (char)(c - ('a' - 'A'));
        }
        if (c != all[i]) {
            return false;
        }
    }
    return s[4] == '\0';
}

bool m17_call_encode(uint8_t out[6], const char *call)
{
    if (out == NULL || call == NULL) {
        return false;
    }
    uint64_t val = 0;
    if (is_broadcast_str(call)) {
        val = 0xFFFFFFFFFFFFULL;
    } else {
        size_t len = strlen(call);
        if (len == 0u || len > 9u) {
            return false;
        }
        size_t start = (call[0] == '#') ? 1u : 0u;
        if (len == start) {
            return false;
        }
        for (int i = (int)len - 1; i >= (int)start; i--) {
            char c = call[i];
            if (c >= 'a' && c <= 'z') {
                c = (char)(c - ('a' - 'A'));
            }
            uint8_t idx = 0xFFu;
            for (uint8_t j = 0; j < 40u; j++) {
                if (c == m17_char_map[j]) {
                    idx = j;
                    break;
                }
            }
            if (idx == 0xFFu) {
                return false;
            }
            val = val * 40ULL + idx;
        }
        if (val == 0ULL) {
            return false;
        }
        if (start != 0u) {
            val += M17_U40_9;
        }
    }
    for (unsigned i = 0; i < 6u; i++) {
        out[5u - i] = (uint8_t)((val >> (8u * i)) & 0xFFu);
    }
    return true;
}

void m17_call_decode(char out[10], const uint8_t in[6])
{
    uint64_t val = 0;
    for (unsigned i = 0; i < 6u; i++) {
        val |= (uint64_t)in[5u - i] << (8u * i);
    }
    unsigned pos = 0;
    if (val >= M17_U40_9) {
        if (val == 0xFFFFFFFFFFFFULL) {
            memcpy(out, "@ALL", 5);
            return;
        }
        if (val > M17_U40_9 && val < M17_U40_9_8) {
            out[pos++] = '#';
            val -= M17_U40_9;
        } else {
            out[0] = '\0';
            return;
        }
    }
    while (val > 0ULL && pos < 9u) {
        out[pos++] = m17_char_map[val % 40ULL];
        val /= 40ULL;
    }
    out[pos] = '\0';
}

bool m17_lsf_build(m17_lsf_t *lsf, const char *src, const char *dst, uint8_t can)
{
    uint8_t sb[6], db[6];
    if (lsf == NULL || src == NULL || dst == NULL || src[0] == '#') {
        return false;
    }
    if (!m17_call_encode(sb, src) || !m17_call_encode(db, dst)) {
        return false;
    }
    memcpy(lsf->dst, db, 6);
    memcpy(lsf->src, sb, 6);
    uint16_t type = (uint16_t)(M17_TYPE_PACKET | M17_TYPE_DATA | M17_TYPE_ENCR_NONE |
                               M17_TYPE_CAN(can));
    lsf->type[0] = (uint8_t)(type >> 8);
    lsf->type[1] = (uint8_t)(type & 0xFFu);
    memset(lsf->meta, 0, sizeof lsf->meta);
    uint8_t raw[28];
    memcpy(&raw[0], lsf->dst, 6);
    memcpy(&raw[6], lsf->src, 6);
    memcpy(&raw[12], lsf->type, 2);
    memcpy(&raw[14], lsf->meta, 14);
    uint16_t crc = m17_crc16(raw, sizeof raw);
    lsf->crc[0] = (uint8_t)(crc >> 8);
    lsf->crc[1] = (uint8_t)(crc & 0xFFu);
    return true;
}

bool m17_lsf_crc_ok(const m17_lsf_t *lsf)
{
    uint8_t raw[28];
    memcpy(&raw[0], lsf->dst, 6);
    memcpy(&raw[6], lsf->src, 6);
    memcpy(&raw[12], lsf->type, 2);
    memcpy(&raw[14], lsf->meta, 14);
    uint16_t want = (uint16_t)(((uint16_t)lsf->crc[0] << 8) | lsf->crc[1]);
    return m17_crc16(raw, sizeof raw) == want;
}

uint8_t m17_lsf_can(const m17_lsf_t *lsf)
{
    uint16_t type = (uint16_t)(((uint16_t)lsf->type[0] << 8) | lsf->type[1]);
    return (uint8_t)((type >> 7) & 0x0Fu);
}

bool m17_lsf_is_packet(const m17_lsf_t *lsf)
{
    return (lsf->type[1] & 0x01u) == 0u;
}

static void conv_encode(uint8_t out[M17_FRAME_BITS], const uint8_t *in, uint16_t in_bits,
                        const uint8_t *punct, uint8_t p_len)
{
    uint8_t sr = 0;
    uint8_t p = 0;
    uint16_t pb = 0;
    for (uint16_t i = 0; i < (uint16_t)(in_bits + M17_FLUSH_BITS); i++) {
        uint8_t b = (i < in_bits) ? (uint8_t)((in[i >> 3] >> (7u - (i & 7u))) & 1u) : 0u;
        uint8_t g[2];
        g[0] = (uint8_t)(b ^ ((sr >> 2) & 1u) ^ ((sr >> 3) & 1u));
        g[1] = (uint8_t)(b ^ (sr & 1u) ^ ((sr >> 1) & 1u) ^ ((sr >> 3) & 1u));
        sr = (uint8_t)(((sr << 1) | b) & 0x0Fu);
        for (uint8_t k = 0; k < 2u; k++) {
            if (punct[p] && pb < M17_FRAME_BITS) {
                out[pb++] = g[k];
            }
            if (++p == p_len) {
                p = 0;
            }
        }
    }
}

static void encode_payload_symbols(int8_t syms[M17_SYM_FRAME], const int8_t swd[M17_SYM_SWD],
                                   const uint8_t enc_bits[M17_FRAME_BITS])
{
    memcpy(syms, swd, M17_SYM_SWD);
    for (uint16_t i = 0; i < M17_SYM_PLD; i++) {
        uint16_t i0 = (uint16_t)(2u * i);
        uint16_t i1 = (uint16_t)(2u * i + 1u);
        uint8_t b1 = (uint8_t)(enc_bits[interleave_idx(i0)] ^ rand_bit(i0));
        uint8_t b0 = (uint8_t)(enc_bits[interleave_idx(i1)] ^ rand_bit(i1));
        syms[M17_SYM_SWD + i] = m17_symbol_map[(b1 << 1) | b0];
    }
}

void m17_encode_lsf_symbols(int8_t syms[M17_SYM_FRAME], const m17_lsf_t *lsf)
{
    uint8_t raw[30];
    uint8_t enc[M17_FRAME_BITS];
    memcpy(&raw[0], lsf->dst, 6);
    memcpy(&raw[6], lsf->src, 6);
    memcpy(&raw[12], lsf->type, 2);
    memcpy(&raw[14], lsf->meta, 14);
    memcpy(&raw[28], lsf->crc, 2);
    conv_encode(enc, raw, M17_LSF_BITS, m17_punct_p1, (uint8_t)sizeof m17_punct_p1);
    encode_payload_symbols(syms, m17_sync_lsf_syms, enc);
}

void m17_encode_pkt_symbols(int8_t syms[M17_SYM_FRAME], const uint8_t chunk[M17_PKT_CHUNK],
                            bool eof, uint8_t fn)
{
    uint8_t raw[26];
    uint8_t enc[M17_FRAME_BITS];
    memcpy(raw, chunk, M17_PKT_CHUNK);
    raw[25] = (uint8_t)(((eof ? 1u : 0u) << 7) | (((uint32_t)fn & 0x1Fu) << 2));
    conv_encode(enc, raw, M17_PKT_BITS, m17_punct_p3, (uint8_t)sizeof m17_punct_p3);
    encode_payload_symbols(syms, m17_sync_pkt_syms, enc);
}

void m17_viterbi_start(m17_viterbi_t *v, const uint8_t soft_bits[M17_FRAME_BITS], bool is_lsf)
{
    /* Derandomize then deinterleave (involution: same pi(i)). */
    for (uint16_t i = 0; i < M17_FRAME_BITS; i++) {
        uint16_t src_i = interleave_idx(i);
        uint8_t s = soft_bits[src_i];
        if (s > M17_SOFT_MAX) {
            s = M17_SOFT_MAX;
        }
        v->soft[i] = rand_bit(src_i) ? (uint8_t)(M17_SOFT_MAX - s) : s;
    }
    v->metrics[0][0] = 0u;
    for (unsigned s = 1u; s < 16u; s++) {
        v->metrics[0][s] = M17_INF_MET;
    }
    v->cur = 0u;
    v->step = 0u;
    v->total_steps = is_lsf ? M17_LSF_STEPS : M17_PKT_STEPS;
    v->soft_idx = 0u;
    v->punct_idx = 0u;
    v->is_lsf = is_lsf;
    v->active = true;
}

static uint8_t next_depunctured_soft(m17_viterbi_t *v)
{
    const uint8_t *punct = v->is_lsf ? m17_punct_p1 : m17_punct_p3;
    const uint8_t p_len = v->is_lsf ? (uint8_t)sizeof m17_punct_p1 : (uint8_t)sizeof m17_punct_p3;
    uint8_t keep = punct[v->punct_idx];
    if (++v->punct_idx == p_len) {
        v->punct_idx = 0u;
    }
    if (keep && v->soft_idx < M17_FRAME_BITS) {
        return v->soft[v->soft_idx++];
    }
    return M17_SOFT_ERASURE;
}

bool m17_viterbi_step(m17_viterbi_t *v, unsigned max_steps)
{
    if (!v->active) {
        return true;
    }
    unsigned done = 0u;
    while (v->step < v->total_steps && done < max_steps) {
        uint8_t s0 = next_depunctured_soft(v);
        uint8_t s1 = next_depunctured_soft(v);
        const uint32_t *prev = v->metrics[v->cur];
        uint32_t *next = v->metrics[v->cur ^ 1u];
        uint16_t hist = 0u;

        for (unsigned st = 0u; st < 16u; st++) {
            uint8_t b = (uint8_t)(st & 1u);
            uint8_t p0 = (uint8_t)(st >> 1);       /* bit 3 of prev state = 0 */
            uint8_t p1 = (uint8_t)(p0 | 8u);       /* bit 3 of prev state = 1 */
            /* Expected outputs for predecessor p0 (bit 3 == 0). */
            uint8_t g0_0 = (uint8_t)(b ^ ((p0 >> 2) & 1u));
            uint8_t g1_0 = (uint8_t)(b ^ (p0 & 1u) ^ ((p0 >> 1) & 1u));
            /* Predecessor p1 has bit 3 == 1, which flips both g0 and g1. */
            uint32_t d0 = (g0_0 ? (uint32_t)(M17_SOFT_MAX - s0) : (uint32_t)s0) +
                          (g1_0 ? (uint32_t)(M17_SOFT_MAX - s1) : (uint32_t)s1);
            uint32_t d1 = (g0_0 ? (uint32_t)s0 : (uint32_t)(M17_SOFT_MAX - s0)) +
                          (g1_0 ? (uint32_t)s1 : (uint32_t)(M17_SOFT_MAX - s1));
            uint32_t m0 = prev[p0] + d0;
            uint32_t m1 = prev[p1] + d1;
            if (m1 < m0) {
                next[st] = m1;
                hist |= (uint16_t)(1u << st);
            } else {
                next[st] = m0;
            }
        }
        v->history[v->step] = hist;
        v->cur ^= 1u;
        v->step++;
        done++;
    }
    if (v->step >= v->total_steps) {
        v->active = false;
        return true;
    }
    return false;
}

static uint32_t viterbi_traceback(const m17_viterbi_t *v, uint8_t *out, size_t out_bytes,
                                  uint16_t data_bits)
{
    memset(out, 0, out_bytes);
    uint8_t st = 0u; /* flushed with 4 zero bits -> always ends in state 0 */
    for (int t = (int)v->total_steps - 1; t >= 0; t--) {
        uint8_t b = (uint8_t)(st & 1u);
        if ((uint16_t)t < data_bits) {
            if (b) {
                out[t >> 3] |= (uint8_t)(1u << (7u - (t & 7)));
            }
        }
        uint8_t hi = (uint8_t)((v->history[t] >> st) & 1u);
        st = (uint8_t)((st >> 1) | (hi << 3));
    }
    return v->metrics[v->cur][0];
}

uint32_t m17_viterbi_finish_lsf(const m17_viterbi_t *v, m17_lsf_t *out)
{
    uint8_t raw[30];
    uint32_t m = viterbi_traceback(v, raw, sizeof raw, M17_LSF_BITS);
    memcpy(out->dst, &raw[0], 6);
    memcpy(out->src, &raw[6], 6);
    memcpy(out->type, &raw[12], 2);
    memcpy(out->meta, &raw[14], 14);
    memcpy(out->crc, &raw[28], 2);
    return m;
}

uint32_t m17_viterbi_finish_pkt(const m17_viterbi_t *v, uint8_t chunk[M17_PKT_CHUNK],
                                bool *eof, uint8_t *fn)
{
    uint8_t raw[26];
    uint32_t m = viterbi_traceback(v, raw, sizeof raw, M17_PKT_BITS);
    memcpy(chunk, raw, M17_PKT_CHUNK);
    if (eof != NULL) {
        *eof = (raw[25] & 0x80u) != 0u;
    }
    if (fn != NULL) {
        *fn = (uint8_t)((raw[25] >> 2) & 0x1Fu);
    }
    return m;
}
