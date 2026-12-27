/*
 * M17 Packet Mode FEC, CRC-16, Base-40 callsigns, framing, and incremental soft Viterbi (HAL-free).
 * Implements M17 Protocol Specification v2.0 constants (K=5, G1=0x19, G2=0x17, P1/P3, QPP
 * interleaver, 46-byte randomizer, CRC-16 0x5935, 4FSK dibit map {+1, +3, -1, -3}).
 */
#ifndef M17_FEC_H
#define M17_FEC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define M17_SPS           10u /* 48000 Hz / 4800 sym/s */
#define M17_SYM_SWD       8u
#define M17_SYM_PLD       184u
#define M17_SYM_FRAME     192u
#define M17_FRAME_BITS    (M17_SYM_PLD * 2u) /* 368 channel bits per 40 ms frame */
#define M17_LSF_BITS      240u               /* 30 bytes */
#define M17_PKT_BITS      206u               /* 25 bytes + 6-bit EOF/counter */
#define M17_FLUSH_BITS    4u
#define M17_LSF_STEPS     (M17_LSF_BITS + M17_FLUSH_BITS) /* 244 */
#define M17_PKT_STEPS     (M17_PKT_BITS + M17_FLUSH_BITS) /* 210 */
#define M17_PKT_CHUNK     25u
#define M17_PKT_MAX_BYTES 825u /* 33 x 25 bytes = 823 data + 2 CRC */

#define M17_SYNC_LSF 0x55F7u
#define M17_SYNC_PKT 0x75FFu
#define M17_EOT_MRKR 0x555Du

#define M17_TYPE_PACKET    0x0000u
#define M17_TYPE_DATA      (1u << 1)
#define M17_TYPE_ENCR_NONE (0u << 3)
#define M17_TYPE_CAN(c)    ((uint16_t)(((uint16_t)(c) & 0x0Fu) << 7))

#define M17_SOFT_MAX     254u /* 0 = strong 0, 254 = strong 1, 127 = exact neutral erasure */
#define M17_SOFT_ERASURE 127u

typedef struct {
    uint8_t dst[6];
    uint8_t src[6];
    uint8_t type[2];
    uint8_t meta[14];
    uint8_t crc[2];
} m17_lsf_t;

typedef struct {
    uint8_t soft[M17_FRAME_BITS]; /* deinterleaved, derandomized soft bits (0..254) */
    uint32_t metrics[2][16];
    uint16_t history[M17_LSF_STEPS];
    uint16_t step;
    uint16_t total_steps;
    uint16_t soft_idx;
    uint8_t punct_idx;
    uint8_t cur;
    bool is_lsf;
    bool active;
} m17_viterbi_t;

extern const int8_t m17_symbol_map[4];
extern const int8_t m17_sync_lsf_syms[M17_SYM_SWD];
extern const int8_t m17_sync_pkt_syms[M17_SYM_SWD];
extern const int8_t m17_eot_syms[M17_SYM_SWD];

/* M17 CRC-16 (poly 0x5935, init 0xFFFF, MSB-first). */
uint16_t m17_crc16(const uint8_t *data, size_t len);

/* Base-40 callsign codec: standard <=9 chars, "#..." <=8 chars, or "@ALL" (0xFFFFFFFFFFFF). */
bool m17_call_encode(uint8_t out[6], const char *call);
void m17_call_decode(char out[10], const uint8_t in[6]);

/* Build an unencrypted Packet-mode LSF with CAN (0..15) and big-endian CRC-16. */
bool m17_lsf_build(m17_lsf_t *lsf, const char *src, const char *dst, uint8_t can);
bool m17_lsf_crc_ok(const m17_lsf_t *lsf);
uint8_t m17_lsf_can(const m17_lsf_t *lsf);
bool m17_lsf_is_packet(const m17_lsf_t *lsf);

/* Encode a 192-symbol LSF or Packet frame (syncword + conv + puncture + interleave + randomize). */
void m17_encode_lsf_symbols(int8_t syms[M17_SYM_FRAME], const m17_lsf_t *lsf);
void m17_encode_pkt_symbols(int8_t syms[M17_SYM_FRAME], const uint8_t chunk[M17_PKT_CHUNK],
                            bool eof, uint8_t fn);

/* Incremental soft-decision K=5 Viterbi decoder.
 * soft_bits[368] are raw channel soft bits (0..254, before derandomize/deinterleave). */
void m17_viterbi_start(m17_viterbi_t *v, const uint8_t soft_bits[M17_FRAME_BITS], bool is_lsf);
bool m17_viterbi_step(m17_viterbi_t *v, unsigned max_steps);
uint32_t m17_viterbi_finish_lsf(const m17_viterbi_t *v, m17_lsf_t *out);
uint32_t m17_viterbi_finish_pkt(const m17_viterbi_t *v, uint8_t chunk[M17_PKT_CHUNK],
                                bool *eof, uint8_t *fn);

#endif /* M17_FEC_H */
