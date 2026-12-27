/* PC unit tests for app/modem/hdlc. */
#include "hdlc.h"
#include "crc16.h"
#include "test_util.h"

#include <string.h>

#define MAX_REC 16
typedef struct {
    int n, n_ok;
    size_t len[MAX_REC];
    bool ok[MAX_REC];
    uint8_t data[MAX_REC][HDLC_MAX_FRAME];
} sink_t;

static void sink_cb(void *ctx, const uint8_t *f, size_t len, bool ok)
{
    sink_t *s = ctx;
    if (s->n < MAX_REC && len <= HDLC_MAX_FRAME) {
        s->len[s->n] = len;
        s->ok[s->n] = ok;
        memcpy(s->data[s->n], f, len);
    }
    s->n++;
    if (ok) {
        s->n_ok++;
    }
}

static uint8_t g_bits[HDLC_TX_MAX_BITS(HDLC_MAX_FRAME, 4, 4) / 8 + 2];

static void feed(hdlc_rx_t *rx, const uint8_t *bits, size_t nbits)
{
    for (size_t i = 0; i < nbits; i++) {
        hdlc_rx_bit(rx, hdlc_bit_at(bits, i));
    }
}

static void rand_fill(uint8_t *p, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        p[i] = (uint8_t)rng_u32();
    }
}

static size_t encode(const uint8_t *f, size_t len, unsigned fb, unsigned fa)
{
    memset(g_bits, 0, sizeof g_bits);
    return hdlc_tx_encode(f, len, fb, fa, g_bits, sizeof g_bits * 8);
}

static void rx_setup(hdlc_rx_t *rx, sink_t *s)
{
    memset(s, 0, sizeof *s);
    hdlc_rx_init(rx, sink_cb, s);
}

static void test_roundtrip_random(void)
{
    static sink_t s;
    static hdlc_rx_t rx;
    uint8_t f[HDLC_MAX_FRAME];
    rng_seed(7);
    for (int k = 0; k < 200; k++) {
        size_t len = 15 + rng_u32() % (338 - 15 + 1);
        rand_fill(f, len);
        rx_setup(&rx, &s);
        size_t nb = encode(f, len, 1 + rng_u32() % 4, 1 + rng_u32() % 4);
        CHECK(nb > 0);
        feed(&rx, g_bits, nb);
        CHECK_EQ_INT(s.n, 1);
        if (s.n == 1) {
            CHECK(s.ok[0]);
            CHECK_EQ_INT(s.len[0], len);
            CHECK(memcmp(s.data[0], f, len) == 0);
        }
    }
}

static void check_pattern(const uint8_t *f, size_t len)
{
    static sink_t s;
    static hdlc_rx_t rx;
    rx_setup(&rx, &s);
    size_t nb = encode(f, len, 2, 2);
    CHECK(nb > 0);
    /* no 6 consecutive ones between the flags */
    size_t first = 16, last = nb - 16;
    int run = 0, max_run = 0;
    for (size_t i = first; i < last; i++) {
        run = hdlc_bit_at(g_bits, i) ? run + 1 : 0;
        if (run > max_run) {
            max_run = run;
        }
    }
    CHECK(max_run < 6);
    feed(&rx, g_bits, nb);
    CHECK_EQ_INT(s.n, 1);
    if (s.n == 1) {
        CHECK(s.ok[0]);
        CHECK_EQ_INT(s.len[0], len);
        CHECK(memcmp(s.data[0], f, len) == 0);
    }
}

static void test_stuffing_edge_bytes(void)
{
    uint8_t f[64];
    memset(f, 0xFF, sizeof f);
    check_pattern(f, sizeof f);
    memset(f, 0x7E, sizeof f);
    check_pattern(f, sizeof f);
    memset(f, 0x3F, sizeof f);
    check_pattern(f, sizeof f);
    for (size_t i = 0; i < sizeof f; i++) {
        f[i] = (i & 1) ? 0xFF : 0x7E;
    }
    check_pattern(f, sizeof f);
}

static void test_shared_flag(void)
{
    static sink_t s;
    static hdlc_rx_t rx;
    static uint8_t cat[HDLC_TX_MAX_BITS(100, 1, 1) / 8 + 2];
    uint8_t f1[40], f2[50];
    rng_seed(3);
    rand_fill(f1, sizeof f1);
    rand_fill(f2, sizeof f2);
    memset(cat, 0, sizeof cat);
    size_t n1 = encode(f1, sizeof f1, 1, 1);
    for (size_t i = 0; i < n1; i++) {
        cat[i >> 3] |= (uint8_t)(hdlc_bit_at(g_bits, i) << (i & 7));
    }
    size_t n2 = encode(f2, sizeof f2, 1, 1);
    size_t total = n1;
    for (size_t i = 8; i < n2; i++, total++) { /* drop f2's opening flag */
        cat[total >> 3] |= (uint8_t)(hdlc_bit_at(g_bits, i) << (total & 7));
    }
    rx_setup(&rx, &s);
    feed(&rx, cat, total);
    CHECK_EQ_INT(s.n, 2);
    if (s.n == 2) {
        CHECK(s.ok[0] && s.ok[1]);
        CHECK(s.len[0] == sizeof f1 && memcmp(s.data[0], f1, sizeof f1) == 0);
        CHECK(s.len[1] == sizeof f2 && memcmp(s.data[1], f2, sizeof f2) == 0);
    }
}

static void test_bit_error_reports_bad_fcs(void)
{
    static sink_t s;
    static hdlc_rx_t rx;
    uint8_t f[60];
    rng_seed(5);
    rand_fill(f, sizeof f);
    int tested = 0;
    for (size_t pos = 12; pos < 200; pos++) {
        size_t nb = encode(f, sizeof f, 1, 1);
        /* flip only a zero with zero neighbours (never a stuffed zero): it becomes
         * an isolated one, so no flag, abort or stuffing change can result */
        if (hdlc_bit_at(g_bits, pos) || hdlc_bit_at(g_bits, pos - 1) ||
            hdlc_bit_at(g_bits, pos + 1)) {
            continue;
        }
        g_bits[pos >> 3] ^= (uint8_t)(1u << (pos & 7));
        rx_setup(&rx, &s);
        feed(&rx, g_bits, nb);
        CHECK_EQ_INT(s.n, 1);
        if (s.n == 1) {
            CHECK(!s.ok[0]);
            tested++;
        }
    }
    CHECK(tested >= 10);
}

static void test_abort(void)
{
    static sink_t s;
    static hdlc_rx_t rx;
    uint8_t f1[60], f2[40];
    rng_seed(9);
    rand_fill(f1, sizeof f1);
    rand_fill(f2, sizeof f2);
    rx_setup(&rx, &s);
    /* frame well past HDLC_MIN_FRAME bytes, abort in the middle, then continued
     * to its closing flag: must produce no callback at all */
    size_t nb = encode(f1, sizeof f1, 1, 1);
    size_t pos = 300;
    for (size_t i = 0; i < pos; i++) {
        hdlc_rx_bit(&rx, hdlc_bit_at(g_bits, i));
    }
    for (int i = 0; i < 8; i++) { /* 8 bits keep octet alignment, so without abort handling a bad-FCS frame would be delivered */
        hdlc_rx_bit(&rx, 1);
    }
    for (size_t i = pos; i < nb; i++) {
        hdlc_rx_bit(&rx, hdlc_bit_at(g_bits, i));
    }
    CHECK_EQ_INT(s.n, 0);
    nb = encode(f2, sizeof f2, 2, 1);
    feed(&rx, g_bits, nb);
    CHECK_EQ_INT(s.n, 1);
    if (s.n == 1) {
        CHECK(s.ok[0]);
        CHECK(memcmp(s.data[0], f2, sizeof f2) == 0);
    }
}

static void test_length_limits(void)
{
    static sink_t s;
    static hdlc_rx_t rx;
    uint8_t f[340];
    rng_seed(11);
    rand_fill(f, sizeof f);

    rx_setup(&rx, &s);
    feed(&rx, g_bits, encode(f, 15, 1, 1));
    CHECK_EQ_INT(s.n, 1);

    rx_setup(&rx, &s);
    feed(&rx, g_bits, encode(f, 14, 1, 1));
    CHECK_EQ_INT(s.n, 0);

    rx_setup(&rx, &s);
    feed(&rx, g_bits, encode(f, 338, 1, 1));
    CHECK_EQ_INT(s.n, 1);
    if (s.n == 1) {
        CHECK_EQ_INT(s.len[0], 338);
    }

    rx_setup(&rx, &s);
    feed(&rx, g_bits, encode(f, 339, 1, 1));
    CHECK_EQ_INT(s.n, 0);

    /* an over-long frame must not block the next one */
    rx_setup(&rx, &s);
    feed(&rx, g_bits, encode(f, 339, 1, 1));
    feed(&rx, g_bits, encode(f, 30, 1, 1));
    CHECK_EQ_INT(s.n, 1);
    if (s.n == 1) {
        CHECK(s.ok[0]);
        CHECK_EQ_INT(s.len[0], 30);
    }
}

static void test_misaligned_dropped(void)
{
    static sink_t s;
    static hdlc_rx_t rx;
    uint8_t f[50];
    rng_seed(13);
    rand_fill(f, sizeof f);
    for (size_t pos = 30; pos < 200; pos += 7) {
        size_t nb = encode(f, sizeof f, 1, 1);
        rx_setup(&rx, &s);
        for (size_t i = 0; i < nb; i++) {
            if (i != pos) {
                hdlc_rx_bit(&rx, hdlc_bit_at(g_bits, i));
            }
        }
        CHECK_EQ_INT(s.n_ok, 0);
    }
}

static void test_encode_overflow(void)
{
    uint8_t f[50];
    uint8_t out[512];
    rng_seed(15);
    rand_fill(f, sizeof f);
    size_t need = hdlc_tx_encode(f, sizeof f, 1, 1, out, sizeof out * 8);
    CHECK(need > 0);
    CHECK_EQ_INT(hdlc_tx_encode(f, sizeof f, 1, 1, out, need), need);
    CHECK_EQ_INT(hdlc_tx_encode(f, sizeof f, 1, 1, out, need - 1), 0);
}

static void test_stream_matches_encode(void)
{
    static const size_t lens[] = { 1, 2, 17, 100, 337, 338 };
    static const size_t chunks[] = { 16, 17, 64, 256, 4096 };
    static const unsigned flags[2][2] = { { 1, 1 }, { 3, 2 } };
    static uint8_t f[338];
    static uint8_t ref[HDLC_TX_MAX_BITS(338, 3, 2) / 8 + 2];
    static uint8_t chunk[4096 / 8 + 1];
    rng_seed(21);
    for (size_t li = 0; li < 7; li++) {
        size_t len = li < 6 ? lens[li] : 338;
        if (li < 6) {
            rand_fill(f, len);
        } else {
            memset(f, 0xFF, len);
        }
        for (int fi = 0; fi < 2; fi++) {
            unsigned fb = flags[fi][0], fa = flags[fi][1];
            memset(ref, 0, sizeof ref);
            size_t total = hdlc_tx_encode(f, len, fb, fa, ref, sizeof ref * 8);
            CHECK(total > 0);
            for (size_t ci = 0; ci < 5; ci++) {
                hdlc_tx_stream_t s;
                hdlc_tx_stream_begin(&s, f, len, fb, fa);
                size_t got = 0;
                bool same = true;
                for (;;) {
                    memset(chunk, 0, sizeof chunk);
                    size_t n = hdlc_tx_stream_next(&s, chunk, chunks[ci]);
                    if (n == 0) {
                        break;
                    }
                    for (size_t i = 0; i < n; i++, got++) {
                        if (got >= total || hdlc_bit_at(chunk, i) != hdlc_bit_at(ref, got)) {
                            same = false;
                        }
                    }
                }
                CHECK(same);
                CHECK_EQ_INT(got, total);
                CHECK_EQ_INT(hdlc_tx_stream_next(&s, chunk, chunks[ci]), 0);
            }
        }
    }
}

static void test_stream_frame_done(void)
{
    uint8_t f[40];
    uint8_t chunk[2];
    hdlc_tx_stream_t s;
    rng_seed(22);
    rand_fill(f, sizeof f);
    hdlc_tx_stream_begin(&s, f, sizeof f, 1, 4);
    CHECK(!hdlc_tx_stream_frame_done(&s));
    bool done_seen = false;
    int flag_chunks_after_done = 0;
    for (;;) {
        size_t n = hdlc_tx_stream_next(&s, chunk, 16);
        if (n == 0) {
            break;
        }
        if (done_seen) {
            CHECK(hdlc_tx_stream_frame_done(&s));
            flag_chunks_after_done++;
        } else if (hdlc_tx_stream_frame_done(&s)) {
            done_seen = true;
        }
    }
    CHECK(done_seen);
    CHECK(flag_chunks_after_done >= 1);
}

static void test_idle_and_noise_bits(void)
{
    static sink_t s;
    static hdlc_rx_t rx;
    rng_seed(17);
    rx_setup(&rx, &s);
    for (int i = 0; i < 100000; i++) {
        hdlc_rx_bit(&rx, (int)(rng_u32() >> 31));
    }
    CHECK_EQ_INT(s.n_ok, 0);
}

/* fcs_ok of every delivered frame equals the CRC recomputed from scratch over frame + FCS, on one
 * long stream mixing good frames, frames with a flipped bit, noise, aborts and over-long frames
 * (the receiver keeps a running CRC; every way a frame starts over must reset it). */
static int g_rc_good, g_rc_bad, g_rc_wrong;

static void recompute_cb(void *ctx, const uint8_t *f, size_t len, bool ok)
{
    (void)ctx;
    bool ref = crc16_update(CRC16_INIT, f, len + 2u) == CRC16_RESIDUE;
    g_rc_wrong += ref != ok;
    if (ok) {
        g_rc_good++;
    } else {
        g_rc_bad++;
    }
}

static void test_running_crc_matches_recompute(void)
{
    static hdlc_rx_t rx;
    static uint8_t f[HDLC_MAX_FRAME];
    hdlc_rx_init(&rx, recompute_cb, NULL);
    g_rc_good = g_rc_bad = g_rc_wrong = 0;
    rng_seed(31);
    for (int seg = 0; seg < 400; seg++) {
        switch (rng_u32() % 5u) {
        case 0:
        case 1: { /* good frame, or the same with one bit flipped inside */
            size_t len = 15u + rng_u32() % (338u - 15u + 1u);
            rand_fill(f, len);
            unsigned fb = 1u + rng_u32() % 2u, fa = 1u + rng_u32() % 2u;
            size_t nb = encode(f, len, fb, fa);
            if (rng_u32() % 2u) {
                size_t lo = 8u * fb, span = nb - 8u * fb - 8u * fa;
                size_t k = lo + rng_u32() % span;
                g_bits[k / 8u] ^= (uint8_t)(1u << (k % 8u));
            }
            feed(&rx, g_bits, nb);
            break;
        }
        case 2: /* noise */
            for (uint32_t i = rng_u32() % 201u; i > 0; i--) {
                hdlc_rx_bit(&rx, (int)(rng_u32() & 1u));
            }
            break;
        case 3: /* abort */
            for (int i = 0; i < 7; i++) {
                hdlc_rx_bit(&rx, 1);
            }
            break;
        default: /* flag, then more bytes than HDLC_MAX_FRAME (bits 0,1,0,1...: bytes 0xAA, no stuffing) */
            for (int i = 0; i < 8; i++) {
                hdlc_rx_bit(&rx, (HDLC_FLAG >> i) & 1);
            }
            for (size_t i = 0; i < 8u * (HDLC_MAX_FRAME + 10u); i++) {
                hdlc_rx_bit(&rx, (int)(i & 1u));
            }
            break;
        }
    }
    CHECK_EQ_INT(g_rc_wrong, 0);
    CHECK(g_rc_good > 50); /* ~80 clean frames of 400 segments */
    CHECK(g_rc_bad > 10);
}

int main(void)
{
    test_roundtrip_random();
    test_stuffing_edge_bytes();
    test_shared_flag();
    test_bit_error_reports_bad_fcs();
    test_abort();
    test_length_limits();
    test_misaligned_dropped();
    test_encode_overflow();
    test_stream_matches_encode();
    test_stream_frame_done();
    test_idle_and_noise_bits();
    test_running_crc_matches_recompute();
    return test_summary("test_hdlc");
}
