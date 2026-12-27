/*
 * AX.25 (KISS) <-> M17 Packet bridge (HAL-free).
 *
 * TX: Encapsulates any AX.25 frame (15..338 bytes, no FCS) inside M17 Packet Mode with
 *     Protocol ID 0x01 (AX.25) and big-endian M17 CRC-16; derives LSF SRC/DST from the
 *     AX.25 header (broadcast/APRS destinations map to @ALL).
 * RX: Extracts 0x01 (AX.25) verbatim; synthesizes valid AX.25 UI frames from native M17
 *     0x02 (APRS) and 0x05 (SMS) packets; ignores other protocols cleanly.
 */
#ifndef M17_BRIDGE_H
#define M17_BRIDGE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "m17_fec.h"

enum {
    M17_PKT_PROTO_RAW = 0x00,
    M17_PKT_PROTO_AX25 = 0x01,
    M17_PKT_PROTO_APRS = 0x02,
    M17_PKT_PROTO_6LOWPAN = 0x03,
    M17_PKT_PROTO_IPV4 = 0x04,
    M17_PKT_PROTO_SMS = 0x05,
    M17_PKT_PROTO_WINLINK = 0x06
};

#define M17_AX25_MIN_LEN 15u  /* DST(7) + SRC(7) + CTRL(1) */
#define M17_AX25_MAX_LEN 338u /* HDLC_MAX_FRAME */
#define M17_TX_PKT_MAX   (1u + M17_AX25_MAX_LEN + 2u) /* 341 bytes = 14 M17 packet frames */

/* Encode an AX.25 frame into an M17 LSF + packet buffer [0x01, ax25..., crc_hi, crc_lo].
 * Returns total packet byte count (ax25_len + 3), or 0 if invalid / buffer too small. */
size_t m17_bridge_encode_ax25(const uint8_t *ax25, size_t ax25_len, uint8_t can, m17_lsf_t *lsf,
                              uint8_t *pkt_out, size_t pkt_max);

/* Decode a received M17 packet buffer [proto, payload..., crc_hi, crc_lo] with its LSF.
 * Sets *crc_ok (if non-NULL) to whether the M17 packet CRC-16 matched.
 * Returns AX.25 frame length written to ax25_out, or 0 if CRC failed / unsupported / invalid. */
size_t m17_bridge_decode(const m17_lsf_t *lsf, const uint8_t *pkt, size_t pkt_len,
                         uint8_t *ax25_out, size_t ax25_max, bool *crc_ok);

#endif /* M17_BRIDGE_H */
