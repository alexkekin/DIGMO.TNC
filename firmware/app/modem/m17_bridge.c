/* AX.25 (KISS) <-> M17 Packet bridge. */
#include "m17_bridge.h"

#include <string.h>

#include "ax25_call.h"

/* Extract an AX.25 7-byte address field into a NUL-terminated ASCII callsign ("CALL" or "CALL-N").
 * Returns true if the callsign has 1..6 valid uppercase alphanumeric characters. */
static bool ax25_addr_to_ascii(const uint8_t addr[7], char out[10])
{
    ax25_call_t c;
    for (unsigned i = 0; i < 6u; i++) {
        c.call[i] = (char)(addr[i] >> 1);
    }
    c.ssid = (uint8_t)((addr[6] >> 1) & 0x0Fu);
    if (!ax25_call_valid(&c) || !ax25_call_is_set(&c)) {
        return false;
    }
    size_t n = ax25_call_format(&c, out, 10u);
    return n > 0u && n < 10u;
}

static bool is_broadcast_ax25_dst(const char *call)
{
    if (call[0] == 'A' && call[1] == 'P') {
        return true; /* APRS tocalls (APRS, APDR16, APZ..., etc.) */
    }
    static const char *const bcast[] = { "CQ", "BEACON", "IDENT", "ID", "ALL", "QST" };
    for (size_t i = 0; i < sizeof bcast / sizeof bcast[0]; i++) {
        size_t blen = strlen(bcast[i]);
        if (strncmp(call, bcast[i], blen) == 0 && (call[blen] == '\0' || call[blen] == '-')) {
            return true;
        }
    }
    return false;
}

size_t m17_bridge_encode_ax25(const uint8_t *ax25, size_t ax25_len, uint8_t can, m17_lsf_t *lsf,
                              uint8_t *pkt_out, size_t pkt_max)
{
    if (ax25 == NULL || lsf == NULL || pkt_out == NULL || ax25_len < M17_AX25_MIN_LEN ||
        ax25_len > M17_AX25_MAX_LEN || pkt_max < ax25_len + 3u) {
        return 0u;
    }

    char dst_str[10];
    char src_str[10];
    const char *m17_src = "DIGMO";
    const char *m17_dst = "@ALL";

    if (ax25_addr_to_ascii(&ax25[7], src_str)) {
        m17_src = src_str;
    }
    if (ax25_addr_to_ascii(&ax25[0], dst_str) && !is_broadcast_ax25_dst(dst_str)) {
        m17_dst = dst_str;
    }
    if (!m17_lsf_build(lsf, m17_src, m17_dst, can)) {
        /* Fallback to safe defaults if anything unexpected slipped through. */
        if (!m17_lsf_build(lsf, "DIGMO", "@ALL", can)) {
            return 0u;
        }
    }

    pkt_out[0] = M17_PKT_PROTO_AX25;
    memcpy(&pkt_out[1], ax25, ax25_len);
    uint16_t crc = m17_crc16(pkt_out, 1u + ax25_len);
    pkt_out[1u + ax25_len] = (uint8_t)(crc >> 8);
    pkt_out[2u + ax25_len] = (uint8_t)(crc & 0xFFu);
    return ax25_len + 3u;
}

/* Parse an M17 decoded callsign into an AX.25 callsign; fall back to `fallback` if unparseable. */
static void m17_to_ax25_call(const char *m17_call, const char *fallback, ax25_call_t *out)
{
    size_t len = strlen(m17_call);
    if (len > 0u && m17_call[0] != '@' && m17_call[0] != '#' &&
        ax25_call_parse(m17_call, len, out) && ax25_call_is_set(out)) {
        return;
    }
    (void)ax25_call_parse(fallback, strlen(fallback), out);
}

size_t m17_bridge_decode(const m17_lsf_t *lsf, const uint8_t *pkt, size_t pkt_len,
                         uint8_t *ax25_out, size_t ax25_max, bool *crc_ok)
{
    if (crc_ok != NULL) {
        *crc_ok = false;
    }
    if (lsf == NULL || pkt == NULL || ax25_out == NULL || pkt_len < 3u) {
        return 0u;
    }
    uint16_t want = (uint16_t)(((uint16_t)pkt[pkt_len - 2u] << 8) | pkt[pkt_len - 1u]);
    if (m17_crc16(pkt, pkt_len - 2u) != want) {
        return 0u;
    }
    if (crc_ok != NULL) {
        *crc_ok = true;
    }

    uint8_t proto = pkt[0];
    const uint8_t *payload = &pkt[1];
    size_t payload_len = pkt_len - 3u;

    if (proto == M17_PKT_PROTO_AX25) {
        if (payload_len < M17_AX25_MIN_LEN || payload_len > M17_AX25_MAX_LEN ||
            payload_len > ax25_max) {
            return 0u;
        }
        memcpy(ax25_out, payload, payload_len);
        return payload_len;
    }

    if (proto == M17_PKT_PROTO_APRS || proto == M17_PKT_PROTO_SMS) {
        if (proto == M17_PKT_PROTO_SMS) {
            while (payload_len > 0u && payload[payload_len - 1u] == '\0') {
                payload_len--;
            }
        }
        if (ax25_max < 16u) {
            return 0u;
        }
        size_t max_info = ax25_max < M17_AX25_MAX_LEN ? ax25_max - 16u : M17_AX25_MAX_LEN - 16u;
        if (payload_len > max_info) {
            payload_len = max_info;
        }

        char dst_str[10];
        char src_str[10];
        m17_call_decode(dst_str, lsf->dst);
        m17_call_decode(src_str, lsf->src);

        ax25_call_t dst_c, src_c;
        m17_to_ax25_call(dst_str, proto == M17_PKT_PROTO_APRS ? "APZM17" : "M17SMS", &dst_c);
        m17_to_ax25_call(src_str, "M17", &src_c);

        ax25_call_to_addr(&dst_c, &ax25_out[0]);
        ax25_out[6] |= 0x80u; /* command frame C-bit = 1 on DST */
        ax25_call_to_addr(&src_c, &ax25_out[7]);
        ax25_out[13] |= 0x01u; /* end of address list */
        ax25_out[14] = 0x03u;  /* UI control */
        ax25_out[15] = 0xF0u;  /* no layer 3 */
        if (payload_len > 0u) {
            memcpy(&ax25_out[16], payload, payload_len);
        }
        return 16u + payload_len;
    }

    return 0u;
}
