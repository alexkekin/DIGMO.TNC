/* Unit tests for FX.25 correlation tags, RX scanner, and TX encoder. */
#include "fx25.h"
#include "hdlc.h"
#include "test_util.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    int calls;
    int last_err;
    uint8_t last_data[RS_MAX_N];
    size_t last_k;
    int hdlc_calls;
    bool last_fcs_ok;
    uint8_t last_frame[HDLC_MAX_FRAME];
    size_t last_len;
    hdlc_rx_t hdlc;
} fx25_test_ctx_t;

static void on_hdlc(void *ctx, const uint8_t *frame, size_t len, bool fcs_ok)
{
    fx25_test_ctx_t *t = ctx;
    t->hdlc_calls++;
    t->last_fcs_ok = fcs_ok;
    t->last_len = len;
    if (len <= sizeof t->last_frame) {
        memcpy(t->last_frame, frame, len);
    }
}

static void on_cw(void *ctx, const uint8_t *data, size_t k, int err_bytes)
{
    fx25_test_ctx_t *t = ctx;
    t->calls++;
    t->last_err = err_bytes;
    t->last_k = k;
    if (data != NULL && k > 0u) {
        memcpy(t->last_data, data, k);
        hdlc_rx_init(&t->hdlc, on_hdlc, t);
        for (size_t i = 0; i < k; i++) {
            for (int b = 0; b < 8; b++) {
                hdlc_rx_bit(&t->hdlc, (data[i] >> b) & 1);
            }
        }
    }
}

static unsigned popcnt64(uint64_t x)
{
    unsigned c = 0;
    while (x != 0u) {
        x &= x - 1u;
        c++;
    }
    return c;
}

static void test_tags_hamming_distance(void)
{
    size_t count = 0;
    const fx25_tag_t *tags = fx25_tags(&count);
    CHECK_EQ_INT(count, 11);
    for (size_t i = 0; i < count; i++) {
        CHECK_EQ_INT(tags[i].n, tags[i].k + tags[i].nroots);
        CHECK(tags[i].n <= RS_MAX_N);
        for (size_t j = i + 1; j < count; j++) {
            unsigned d = popcnt64(tags[i].tag ^ tags[j].tag);
            CHECK(d >= 16u);
        }
    }
}

static void feed_bytes(fx25_rx_t *rx, const uint8_t *buf, size_t len, rs_scratch_t *sc)
{
    for (size_t i = 0; i < len; i++) {
        for (int b = 0; b < 8; b++) {
            fx25_rx_bit(rx, (buf[i] >> b) & 1, sc);
        }
    }
}

static void make_ax25_ui(uint8_t *out, size_t info_len)
{
    /* Minimal valid AX.25 UI frame: DST(7) + SRC(7) + CTRL(1) + PID(1) + INFO */
    static const uint8_t hdr[16] = {
        'A' << 1, 'P' << 1, 'R' << 1, 'S' << 1, ' ' << 1, ' ' << 1, 0x60,
        'N' << 1, '0' << 1, 'C' << 1, 'A' << 1, 'L' << 1, 'L' << 1, 0x61,
        0x03, 0xF0
    };
    memcpy(out, hdr, 16);
    for (size_t i = 0; i < info_len; i++) {
        out[16 + i] = (uint8_t)('A' + (i % 26));
    }
}

static void test_tx_rx_roundtrip_and_modes(void)
{
    static const fx25_mode_t modes[] = { FX25_MODE_16, FX25_MODE_32, FX25_MODE_64, FX25_MODE_AUTO };
    static const size_t info_lens[] = { 4, 25, 60, 120, 160 };
    uint8_t frame[HDLC_MAX_FRAME];
    uint8_t tx_buf[FX25_MAX_TX_BYTES];
    rs_scratch_t sc;
    fx25_test_ctx_t t;
    fx25_rx_t rx;

    for (size_t m = 0; m < sizeof(modes) / sizeof(modes[0]); m++) {
        for (size_t il = 0; il < sizeof(info_lens) / sizeof(info_lens[0]); il++) {
            size_t flen = 16u + info_lens[il];
            make_ax25_ui(frame, info_lens[il]);
            size_t tx_len = fx25_tx_encode(modes[m], frame, flen, tx_buf);
            CHECK(tx_len > FX25_TAG_BYTES);
            CHECK(tx_len <= FX25_MAX_TX_BYTES);

            memset(&t, 0, sizeof t);
            fx25_rx_init(&rx, on_cw, &t);
            /* Send a couple of preamble 0x7E flags first. */
            uint8_t pre[2] = { 0x7E, 0x7E };
            feed_bytes(&rx, pre, sizeof pre, &sc);
            feed_bytes(&rx, tx_buf, tx_len, &sc);

            CHECK_EQ_INT(t.calls, 1);
            CHECK_EQ_INT(t.last_err, 0);
            CHECK_EQ_INT(t.hdlc_calls, 1);
            CHECK(t.last_fcs_ok);
            CHECK_EQ_INT(t.last_len, flen);
            CHECK(memcmp(t.last_frame, frame, flen) == 0);
        }
    }
}

static void test_tag_errors_and_codeword_recovery(void)
{
    uint8_t frame[64];
    uint8_t tx_buf[FX25_MAX_TX_BYTES];
    make_ax25_ui(frame, 30); /* 46 bytes AX.25 -> RS(96,64) in AUTO (nroots=32, t=16) */
    size_t flen = 46u;
    size_t tx_len = fx25_tx_encode(FX25_MODE_AUTO, frame, flen, tx_buf);
    CHECK(tx_len > FX25_TAG_BYTES);

    /* Flip 6 bits in tag (FX25_TAG_MAX_ERR). */
    tx_buf[0] ^= 0x05u; /* 2 bits */
    tx_buf[3] ^= 0x11u; /* 2 bits */
    tx_buf[7] ^= 0x82u; /* 2 bits */

    /* Corrupt 10 bytes in codeword (<= 16). */
    for (int i = 0; i < 10; i++) {
        tx_buf[FX25_TAG_BYTES + (size_t)i * 5u] ^= (uint8_t)(0x55u + i);
    }

    fx25_test_ctx_t t;
    memset(&t, 0, sizeof t);
    rs_scratch_t sc;
    fx25_rx_t rx;
    fx25_rx_init(&rx, on_cw, &t);
    feed_bytes(&rx, tx_buf, tx_len, &sc);

    CHECK_EQ_INT(t.calls, 1);
    CHECK_EQ_INT(t.last_err, 10);
    CHECK_EQ_INT(t.hdlc_calls, 1);
    CHECK(t.last_fcs_ok);
    CHECK_EQ_INT(t.last_len, flen);
    CHECK(memcmp(t.last_frame, frame, flen) == 0);
}

static void test_uncorrectable_recovers_for_next_frame(void)
{
    uint8_t frame[64];
    uint8_t bad_buf[FX25_MAX_TX_BYTES];
    uint8_t good_buf[FX25_MAX_TX_BYTES];
    make_ax25_ui(frame, 30);
    size_t flen = 46u;
    size_t tx_len = fx25_tx_encode(FX25_MODE_16, frame, flen, good_buf);
    CHECK(tx_len > FX25_TAG_BYTES);
    memcpy(bad_buf, good_buf, tx_len);
    /* Corrupt 12 bytes (> t=8 for nroots=16). */
    for (int i = 0; i < 12; i++) {
        bad_buf[FX25_TAG_BYTES + (size_t)i * 2u] ^= 0xFFu;
    }

    fx25_test_ctx_t t;
    memset(&t, 0, sizeof t);
    rs_scratch_t sc;
    fx25_rx_t rx;
    fx25_rx_init(&rx, on_cw, &t);
    feed_bytes(&rx, bad_buf, tx_len, &sc);
    CHECK_EQ_INT(t.calls, 1);
    CHECK_EQ_INT(t.last_err, -1);

    /* Next valid frame must immediately be detected and decoded. */
    feed_bytes(&rx, good_buf, tx_len, &sc);
    CHECK_EQ_INT(t.calls, 2);
    CHECK_EQ_INT(t.last_err, 0);
    CHECK_EQ_INT(t.hdlc_calls, 1);
    CHECK(t.last_fcs_ok);
    CHECK(memcmp(t.last_frame, frame, flen) == 0);
}

static void test_off_and_oversized_return_zero(void)
{
    uint8_t frame[320];
    uint8_t tx_buf[FX25_MAX_TX_BYTES];
    make_ax25_ui(frame, 30);
    CHECK_EQ_INT(fx25_tx_encode(FX25_MODE_OFF, frame, 46u, tx_buf), 0);

    make_ax25_ui(frame, 300);
    CHECK_EQ_INT(fx25_tx_encode(FX25_MODE_AUTO, frame, 316u, tx_buf), 0);
    CHECK_EQ_INT(fx25_tx_encode(FX25_MODE_16, frame, 316u, tx_buf), 0);
    CHECK_EQ_INT(fx25_tx_encode(FX25_MODE_64, frame, 316u, tx_buf), 0);
}

int main(void)
{
    test_tags_hamming_distance();
    test_tx_rx_roundtrip_and_modes();
    test_tag_errors_and_codeword_recovery();
    test_uncorrectable_recovers_for_next_frame();
    test_off_and_oversized_return_zero();
    return test_summary("test_fx25");
}
