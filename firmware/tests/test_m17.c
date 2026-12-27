/* PC unit tests for M17 Packet Mode (m17_fec, m17_bridge, and later m17_mod/m17_demod). */
#include "m17_bridge.h"
#include "m17_demod.h"
#include "m17_fec.h"
#include "m17_mod.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ax25_call.h"
#include "test_util.h"

/* Convert ideal symbols {-3,-1,+1,+3} into channel soft bits [0..254] (0 = 0, 254 = 1). */
static void syms_to_soft(const int8_t syms[M17_SYM_PLD], uint8_t soft[M17_FRAME_BITS])
{
    for (unsigned i = 0; i < M17_SYM_PLD; i++) {
        int s = syms[i];
        /* dibit map: +1 -> 00, +3 -> 01, -1 -> 10, -3 -> 11 */
        uint8_t b1 = (s < 0) ? M17_SOFT_MAX : 0u;
        uint8_t b0 = (s == 3 || s == -3) ? M17_SOFT_MAX : 0u;
        soft[2u * i] = b1;
        soft[2u * i + 1u] = b0;
    }
}

static void test_crc_and_callsigns(void)
{
    /* Official M17 specification CRC-16 test vector. */
    CHECK_EQ_INT(m17_crc16((const uint8_t *)"123456789", 9u), 0x772Bu);

    uint8_t b[6];
    char out[10];
    static const char *const calls[] = { "SP5WWP", "DIGMO", "N0CALL-15", "R3ABC-9", "@ALL",
                                         "W1AW/P", "#TEST1" };
    for (size_t i = 0; i < sizeof calls / sizeof calls[0]; i++) {
        CHECK(m17_call_encode(b, calls[i]));
        m17_call_decode(out, b);
        CHECK(strcmp(out, calls[i]) == 0);
    }
    /* @ALL must be 0xFFFFFFFFFFFF */
    CHECK(m17_call_encode(b, "@all"));
    for (int i = 0; i < 6; i++) {
        CHECK_EQ_INT(b[i], 0xFF);
    }
    /* Lowercase folds to uppercase */
    CHECK(m17_call_encode(b, "n0call-1"));
    m17_call_decode(out, b);
    CHECK(strcmp(out, "N0CALL-1") == 0);
    /* Invalid callsigns rejected */
    CHECK(!m17_call_encode(b, ""));
    CHECK(!m17_call_encode(b, "   "));
    CHECK(!m17_call_encode(b, "TOOLONGCAL"));
    CHECK(!m17_call_encode(b, "BAD$CHAR"));
}

static void test_fec_lsf_and_pkt_incremental(void)
{
    m17_lsf_t lsf_tx, lsf_rx;
    CHECK(m17_lsf_build(&lsf_tx, "N0CALL-7", "SP5WWP", 5u));
    CHECK(m17_lsf_crc_ok(&lsf_tx));
    CHECK(m17_lsf_is_packet(&lsf_tx));
    CHECK_EQ_INT(m17_lsf_can(&lsf_tx), 5);

    int8_t syms[M17_SYM_FRAME];
    m17_encode_lsf_symbols(syms, &lsf_tx);
    CHECK(memcmp(syms, m17_sync_lsf_syms, M17_SYM_SWD) == 0);

    uint8_t soft[M17_FRAME_BITS];
    syms_to_soft(&syms[M17_SYM_SWD], soft);

    /* Flip 10 spaced channel bits to stress FEC correction. */
    for (unsigned k = 0; k < 10u; k++) {
        unsigned idx = k * 35u + 7u;
        soft[idx] = (uint8_t)(M17_SOFT_MAX - soft[idx]);
    }

    m17_viterbi_t v;
    m17_viterbi_start(&v, soft, true);
    unsigned rounds = 0;
    while (!m17_viterbi_step(&v, 32u)) {
        rounds++;
    }
    CHECK(rounds == 7u); /* ceil(244 / 32) = 8 calls, 7 false + 1 true */
    uint32_t metric = m17_viterbi_finish_lsf(&v, &lsf_rx);
    CHECK(metric > 0u);
    CHECK(m17_lsf_crc_ok(&lsf_rx));
    CHECK(memcmp(&lsf_tx, &lsf_rx, sizeof lsf_tx) == 0);

    /* Packet frame encode -> incremental Viterbi decode, including exact fn=25 on eof=true. */
    static const struct {
        bool eof;
        uint8_t fn;
    } cases[] = { { false, 0 }, { false, 13 }, { false, 31 }, { true, 1 }, { true, 25 } };
    for (size_t c = 0; c < sizeof cases / sizeof cases[0]; c++) {
        uint8_t tx_chunk[M17_PKT_CHUNK];
        uint8_t rx_chunk[M17_PKT_CHUNK];
        for (unsigned i = 0; i < M17_PKT_CHUNK; i++) {
            tx_chunk[i] = (uint8_t)(i * 11u + c * 37u);
        }
        m17_encode_pkt_symbols(syms, tx_chunk, cases[c].eof, cases[c].fn);
        CHECK(memcmp(syms, m17_sync_pkt_syms, M17_SYM_SWD) == 0);
        syms_to_soft(&syms[M17_SYM_SWD], soft);
        /* Inject 8 bit errors */
        for (unsigned k = 0; k < 8u; k++) {
            unsigned idx = k * 41u + 3u;
            soft[idx] = (uint8_t)(M17_SOFT_MAX - soft[idx]);
        }
        m17_viterbi_start(&v, soft, false);
        while (!m17_viterbi_step(&v, 32u)) {
        }
        bool rx_eof = false;
        uint8_t rx_fn = 0xFFu;
        (void)m17_viterbi_finish_pkt(&v, rx_chunk, &rx_eof, &rx_fn);
        CHECK_EQ_INT(rx_eof, cases[c].eof);
        CHECK_EQ_INT(rx_fn, cases[c].fn);
        CHECK(memcmp(tx_chunk, rx_chunk, M17_PKT_CHUNK) == 0);
    }
}

static size_t make_ax25_ui(const char *dst, const char *src, const char *info, uint8_t *out)
{
    ax25_call_t dc, sc;
    CHECK(ax25_call_parse(dst, strlen(dst), &dc));
    CHECK(ax25_call_parse(src, strlen(src), &sc));
    ax25_call_to_addr(&dc, &out[0]);
    out[6] |= 0x80u;
    ax25_call_to_addr(&sc, &out[7]);
    out[13] |= 0x01u;
    out[14] = 0x03u;
    out[15] = 0xF0u;
    size_t ilen = strlen(info);
    memcpy(&out[16], info, ilen);
    return 16u + ilen;
}

static void test_bridge(void)
{
    uint8_t ax_tx[M17_AX25_MAX_LEN], ax_rx[M17_AX25_MAX_LEN];
    uint8_t pkt[M17_TX_PKT_MAX];
    m17_lsf_t lsf;
    char call[10];
    bool crc_ok = false;

    /* 1. Direct point-to-point AX.25 frame, exact 25-byte M17 packet (22-byte AX.25 + 3 = 25). */
    size_t tx_len = make_ax25_ui("R3ABC-1", "N0CALL-9", "123456", ax_tx);
    CHECK_EQ_INT(tx_len, 22);
    size_t pkt_len = m17_bridge_encode_ax25(ax_tx, tx_len, 3u, &lsf, pkt, sizeof pkt);
    CHECK_EQ_INT(pkt_len, 25);
    CHECK_EQ_INT(pkt[0], M17_PKT_PROTO_AX25);
    CHECK_EQ_INT(m17_lsf_can(&lsf), 3);
    m17_call_decode(call, lsf.src);
    CHECK(strcmp(call, "N0CALL-9") == 0);
    m17_call_decode(call, lsf.dst);
    CHECK(strcmp(call, "R3ABC-1") == 0);

    size_t rx_len = m17_bridge_decode(&lsf, pkt, pkt_len, ax_rx, sizeof ax_rx, &crc_ok);
    CHECK(crc_ok);
    CHECK_EQ_INT(rx_len, tx_len);
    CHECK(memcmp(ax_tx, ax_rx, tx_len) == 0);

    /* 2. APRS broadcast tocall maps DST to @ALL, while preserving original AX.25 DST verbatim. */
    tx_len = make_ax25_ui("APDR16", "UB3XYZ-7", "!5545.12N/03737.45E>test", ax_tx);
    pkt_len = m17_bridge_encode_ax25(ax_tx, tx_len, 0u, &lsf, pkt, sizeof pkt);
    CHECK(pkt_len == tx_len + 3u);
    m17_call_decode(call, lsf.dst);
    CHECK(strcmp(call, "@ALL") == 0);
    rx_len = m17_bridge_decode(&lsf, pkt, pkt_len, ax_rx, sizeof ax_rx, &crc_ok);
    CHECK(crc_ok && rx_len == tx_len && memcmp(ax_tx, ax_rx, tx_len) == 0);

    /* 3. Native M17 SMS (0x05, NUL-terminated) -> synthesized AX.25 UI frame. */
    CHECK(m17_lsf_build(&lsf, "SP5WWP", "@ALL", 0u));
    const char *sms = "Hello M17";
    pkt[0] = M17_PKT_PROTO_SMS;
    memcpy(&pkt[1], sms, strlen(sms) + 1u); /* include trailing NUL */
    size_t sms_data = 1u + strlen(sms) + 1u;
    uint16_t crc = m17_crc16(pkt, sms_data);
    pkt[sms_data] = (uint8_t)(crc >> 8);
    pkt[sms_data + 1u] = (uint8_t)(crc & 0xFFu);
    rx_len = m17_bridge_decode(&lsf, pkt, sms_data + 2u, ax_rx, sizeof ax_rx, &crc_ok);
    CHECK(crc_ok);
    CHECK_EQ_INT(rx_len, 16u + strlen(sms));
    CHECK_EQ_INT(ax_rx[14], 0x03);
    CHECK_EQ_INT(ax_rx[15], 0xF0);
    CHECK(memcmp(&ax_rx[16], sms, strlen(sms)) == 0);
    ax25_call_t expect_src, expect_dst;
    CHECK(ax25_call_parse("SP5WWP", 6, &expect_src));
    CHECK(ax25_call_parse("M17SMS", 6, &expect_dst));
    CHECK(ax25_call_match_addr(&expect_dst, &ax_rx[0]));
    CHECK(ax25_call_match_addr(&expect_src, &ax_rx[7]));

    /* 4. Native M17 APRS (0x02) -> synthesized AX.25 UI frame with APZM17 DST. */
    const char *aprs = "=5213.00N/02100.00E-M17";
    pkt[0] = M17_PKT_PROTO_APRS;
    memcpy(&pkt[1], aprs, strlen(aprs));
    size_t aprs_data = 1u + strlen(aprs);
    crc = m17_crc16(pkt, aprs_data);
    pkt[aprs_data] = (uint8_t)(crc >> 8);
    pkt[aprs_data + 1u] = (uint8_t)(crc & 0xFFu);
    rx_len = m17_bridge_decode(&lsf, pkt, aprs_data + 2u, ax_rx, sizeof ax_rx, &crc_ok);
    CHECK(crc_ok && rx_len == 16u + strlen(aprs));
    CHECK(ax25_call_parse("APZM17", 6, &expect_dst));
    CHECK(ax25_call_match_addr(&expect_dst, &ax_rx[0]));
    CHECK(memcmp(&ax_rx[16], aprs, strlen(aprs)) == 0);

    /* 5. Unsupported protocol (0x04 IPv4) -> crc_ok true, returns 0. */
    pkt[0] = M17_PKT_PROTO_IPV4;
    crc = m17_crc16(pkt, 5u);
    pkt[5] = (uint8_t)(crc >> 8);
    pkt[6] = (uint8_t)(crc & 0xFFu);
    rx_len = m17_bridge_decode(&lsf, pkt, 7u, ax_rx, sizeof ax_rx, &crc_ok);
    CHECK(crc_ok && rx_len == 0u);

    /* 6. Corrupted packet CRC -> crc_ok false, returns 0. */
    pkt[6] ^= 0x01u;
    rx_len = m17_bridge_decode(&lsf, pkt, 7u, ax_rx, sizeof ax_rx, &crc_ok);
    CHECK(!crc_ok && rx_len == 0u);
}

/* ---- PHY + bridge end-to-end tests ---- */

#define M17_TEST_MAX_S 120000u
static int16_t g_sig[M17_TEST_MAX_S];
static uint8_t g_got[M17_AX25_MAX_LEN];
static size_t g_got_len;
static unsigned g_good, g_bad, g_dcd_on, g_dcd_off;

static void on_m17_frame(void *ctx, const uint8_t *ax25, size_t len, bool ok)
{
    (void)ctx;
    if (ok) {
        g_good++;
        g_got_len = len;
        if (ax25 != NULL && len <= sizeof g_got) {
            memcpy(g_got, ax25, len);
        }
    } else {
        g_bad++;
    }
}

static void on_m17_dcd(void *ctx, bool on)
{
    (void)ctx;
    if (on) {
        g_dcd_on++;
    } else {
        g_dcd_off++;
    }
}

static void reset_rx_counters(void)
{
    g_good = g_bad = g_dcd_on = g_dcd_off = 0u;
    g_got_len = 0u;
}

static size_t mod_one(const uint8_t *ax25, size_t len, uint8_t can, bool tx_invert,
                      uint32_t txdelay_ms, uint8_t gain)
{
    m17_mod_t m;
    m17_mod_init(&m);
    m17_mod_set_cfg(&m, can, tx_invert);
    m17_mod_set_gain(&m, gain);
    CHECK(m17_mod_start_ax25(&m, ax25, len, txdelay_ms));
    size_t n = 0u;
    /* Lead 10 ms silence + modulated burst + 60 ms tail silence (flushes matched filter & Viterbi). */
    memset(g_sig, 0, 480u * sizeof g_sig[0]);
    n += 480u;
    while (m17_mod_busy(&m) && n + 48u <= M17_TEST_MAX_S) {
        n += m17_mod_fill(&m, &g_sig[n], 48u);
    }
    CHECK(!m17_mod_busy(&m));
    size_t tail = 2880u;
    CHECK(n + tail <= M17_TEST_MAX_S);
    memset(&g_sig[n], 0, tail * sizeof g_sig[0]);
    return n + tail;
}

static void run_demod(size_t n, uint8_t rx_can)
{
    static m17_demod_t d;
    reset_rx_counters();
    m17_demod_init(&d, on_m17_frame, on_m17_dcd, NULL);
    m17_demod_set_can(&d, rx_can);
    for (size_t i = 0; i < n; i += 48u) {
        size_t blk = (n - i < 48u) ? (n - i) : 48u;
        m17_demod_process(&d, &g_sig[i], blk);
    }
}

static void test_phy_clean_and_inverted(void)
{
    /* 1. Exact 25-byte M17 packet (22-byte AX.25), clean and RX-inverted. */
    uint8_t ax_short[64];
    size_t slen = make_ax25_ui("R3ABC", "DIGMO-1", "123456", ax_short);
    CHECK_EQ_INT(slen, 22);
    size_t n = mod_one(ax_short, slen, 0u, false, 40u, 255u);
    run_demod(n, 0u);
    CHECK_EQ_INT(g_good, 1);
    CHECK_EQ_INT(g_bad, 0);
    CHECK_EQ_INT(g_got_len, slen);
    CHECK(memcmp(g_got, ax_short, slen) == 0);

    /* Invert entire signal (simulates inverted FM discriminator) -> auto-polarity must decode! */
    for (size_t i = 0; i < n; i++) {
        g_sig[i] = (int16_t)-g_sig[i];
    }
    run_demod(n, 0u);
    CHECK_EQ_INT(g_good, 1);
    CHECK_EQ_INT(g_bad, 0);
    CHECK(g_got_len == slen && memcmp(g_got, ax_short, slen) == 0);

    /* 2. Max-length 338-byte AX.25 frame (14 M17 packet frames) with tx_invert=true and CAN=7. */
    uint8_t ax_max[M17_AX25_MAX_LEN];
    ax25_call_t dc, sc;
    CHECK(ax25_call_parse("TEST", 4, &dc));
    CHECK(ax25_call_parse("DIGMO", 5, &sc));
    ax25_call_to_addr(&dc, &ax_max[0]);
    ax_max[6] |= 0x80u;
    ax25_call_to_addr(&sc, &ax_max[7]);
    ax_max[13] |= 0x01u;
    ax_max[14] = 0x03u;
    ax_max[15] = 0xF0u;
    for (size_t i = 16u; i < sizeof ax_max; i++) {
        ax_max[i] = (uint8_t)((i - 16u) & 0xFFu);
    }
    n = mod_one(ax_max, sizeof ax_max, 7u, true, 120u, 220u);
    /* Wrong CAN must reject cleanly (no good frame). */
    run_demod(n, 0u);
    CHECK_EQ_INT(g_good, 0);
    /* Matching CAN decodes 338 bytes bit-identically. */
    run_demod(n, 7u);
    CHECK_EQ_INT(g_good, 1);
    CHECK_EQ_INT(g_bad, 0);
    CHECK_EQ_INT(g_got_len, sizeof ax_max);
    CHECK(memcmp(g_got, ax_max, sizeof ax_max) == 0);
}

static void test_phy_impairments(void)
{
    uint8_t ax[M17_AX25_MAX_LEN];
    size_t len = make_ax25_ui("APRS", "N0CALL-5",
                              "!5545.12N/03737.45E>DIGMO.TNC M17 Packet Bridge Stress Test 0123456789",
                              ax);

    /* 1. Clock offset +-300 ppm via linear resampling. */
    static int16_t resamp[M17_TEST_MAX_S];
    static const float rates[2] = { 1.0003f, 0.9997f };
    for (int r = 0; r < 2; r++) {
        size_t n = mod_one(ax, len, 0u, false, 40u, 255u);
        size_t m = 0u;
        for (size_t i = 0; i < M17_TEST_MAX_S; i++) {
            float src = (float)i * rates[r];
            size_t idx = (size_t)src;
            if (idx + 1u >= n) {
                break;
            }
            float frac = src - (float)idx;
            resamp[m++] = (int16_t)((float)g_sig[idx] * (1.0f - frac) + (float)g_sig[idx + 1u] * frac);
        }
        memcpy(g_sig, resamp, m * sizeof g_sig[0]);
        run_demod(m, 0u);
        CHECK_EQ_INT(g_good, 1);
        CHECK(g_got_len == len && memcmp(g_got, ax, len) == 0);
    }

    /* 2. DC offset +3500 + 20 Hz first-order HPF baseline wander. */
    size_t n = mod_one(ax, len, 0u, false, 40u, 255u);
    float alpha = 1.0f / (1.0f + 2.0f * 3.14159265f * 20.0f / 48000.0f);
    float prev_x = 0.0f, prev_y = 0.0f;
    for (size_t i = 0; i < n; i++) {
        float x = (float)g_sig[i];
        float y = alpha * (prev_y + x - prev_x);
        prev_x = x;
        prev_y = y;
        float out = y + 3500.0f;
        if (out > 32767.0f) {
            out = 32767.0f;
        } else if (out < -32768.0f) {
            out = -32768.0f;
        }
        g_sig[i] = (int16_t)out;
    }
    run_demod(n, 0u);
    CHECK_EQ_INT(g_good, 1);
    CHECK(g_got_len == len && memcmp(g_got, ax, len) == 0);

    /* 3. AWGN stress: sigma = 3500 across 10 trials (FEC gain test). */
    rng_seed(0x4D3137u);
    unsigned decoded = 0u;
    for (unsigned t = 0; t < 10u; t++) {
        n = mod_one(ax, len, 0u, false, 40u, 255u);
        for (size_t i = 0; i < n; i++) {
            float v = (float)g_sig[i] + rng_gauss() * 3500.0f;
            if (v > 32767.0f) {
                v = 32767.0f;
            } else if (v < -32768.0f) {
                v = -32768.0f;
            }
            g_sig[i] = (int16_t)v;
        }
        run_demod(n, 0u);
        if (g_good == 1u && g_got_len == len && memcmp(g_got, ax, len) == 0) {
            decoded++;
        } else {
            printf("  trial %u failed: good=%u bad=%u dcd_on=%u dcd_off=%u\n",
                   t, g_good, g_bad, g_dcd_on, g_dcd_off);
        }
    }
    printf("m17 AWGN sigma=3500: %u/10\n", decoded);
    CHECK_EQ_INT(decoded, 10);

    /* 4. 2 seconds pure white noise -> 0 false frames, 0 false DCD. */
    rng_seed(0x9917u);
    size_t noise_n = 96000u;
    for (size_t i = 0; i < noise_n; i++) {
        float v = rng_gauss() * 4000.0f;
        if (v > 32767.0f) {
            v = 32767.0f;
        } else if (v < -32768.0f) {
            v = -32768.0f;
        }
        g_sig[i] = (int16_t)v;
    }
    run_demod(noise_n, 0u);
    CHECK_EQ_INT(g_good, 0);
    CHECK_EQ_INT(g_dcd_on, 0);
}

static void test_phy_tones(void)
{
    m17_mod_t m;
    int16_t buf[960];

    /* MARK = steady +3 (~+15000), SPACE = steady -3 (~-15000), ALT = 2400 Hz (+-3). */
    m17_mod_init(&m);
    m17_mod_start_tone(&m, 1u);
    CHECK_EQ_INT(m17_mod_fill(&m, buf, 960u), 960);
    CHECK(buf[480] > 14000 && buf[480] < 16000);

    m17_mod_init(&m);
    m17_mod_start_tone(&m, 2u);
    CHECK_EQ_INT(m17_mod_fill(&m, buf, 960u), 960);
    CHECK(buf[480] < -14000 && buf[480] > -16000);

    m17_mod_init(&m);
    m17_mod_start_tone(&m, 3u);
    CHECK_EQ_INT(m17_mod_fill(&m, buf, 960u), 960);
    unsigned zc = 0u;
    for (size_t i = 100u; i < 900u; i++) {
        if ((buf[i - 1u] <= 0 && buf[i] > 0) || (buf[i - 1u] >= 0 && buf[i] < 0)) {
            zc++;
        }
    }
    /* 800 samples at 48 kHz = 1/60 s; 2400 Hz has 4800 zero crossings/s -> ~80 crossings. */
    CHECK(zc >= 76u && zc <= 84u);
}

int main(void)
{
    test_crc_and_callsigns();
    test_fec_lsf_and_pkt_incremental();
    test_bridge();
    test_phy_clean_and_inverted();
    test_phy_impairments();
    test_phy_tones();
    return test_summary("test_m17");
}
