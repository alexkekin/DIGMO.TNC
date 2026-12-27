/* PC unit tests for app/kiss/kiss. */
#include "kiss.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_failures;

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            printf("%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond);  \
            g_failures++;                                                    \
        }                                                                    \
    } while (0)

/* Records the data frames the decoder reports. */
#define REC_MAX 8
typedef struct {
    int n;
    uint8_t port[REC_MAX];
    size_t len[REC_MAX];
    uint8_t data[REC_MAX][KISS_MAX_DATA];
} rec_t;

static void on_data(void *ctx, uint8_t port, const uint8_t *data, size_t len)
{
    rec_t *r = ctx;
    if (r->n < REC_MAX) {
        r->port[r->n] = port;
        r->len[r->n] = len;
        memcpy(r->data[r->n], data, len);
    }
    r->n++;
}

static void feed(kiss_dec_t *d, const uint8_t *b, size_t n)
{
    kiss_dec_feed(d, b, n);
}

#define FEED(d, ...)                                                         \
    do {                                                                     \
        const uint8_t bytes_[] = { __VA_ARGS__ };                            \
        feed((d), bytes_, sizeof bytes_);                                    \
    } while (0)

static void test_enc_plain(void)
{
    const uint8_t data[2] = { 0x01, 0x02 };
    const uint8_t exp[5] = { 0xC0, 0x10, 0x01, 0x02, 0xC0 };
    uint8_t out[16];
    CHECK(kiss_encode(1, data, 2, out, sizeof out) == 5);
    CHECK(memcmp(out, exp, 5) == 0);
}

static void test_enc_escapes(void)
{
    const uint8_t data[2] = { 0xC0, 0xDB };
    const uint8_t exp[7] = { 0xC0, 0x00, 0xDB, 0xDC, 0xDB, 0xDD, 0xC0 };
    uint8_t out[16];
    CHECK(kiss_encode(0, data, 2, out, sizeof out) == 7);
    CHECK(memcmp(out, exp, 7) == 0);
}

static void test_enc_worst_case(void)
{
    static uint8_t data[KISS_MAX_DATA];
    static uint8_t out[KISS_ENC_MAX];
    memset(data, 0xC0, sizeof data);
    CHECK(KISS_ENC_MAX == 679u);
    CHECK(kiss_encode(0, data, KISS_MAX_DATA, out, KISS_ENC_MAX) == 679u);
    CHECK(kiss_encode(0, data, KISS_MAX_DATA, out, KISS_ENC_MAX - 1u) == 0u);
}

static size_t make_stream(uint8_t *out, size_t max)
{
    uint8_t data[100];
    for (int i = 0; i < 100; i++) {
        data[i] = (uint8_t)i;
    }
    data[10] = 0xC0;
    data[20] = 0xDB;
    size_t n = kiss_encode(0, data, 100, out, max);
    data[0] ^= 0x5Au;
    n += kiss_encode(0, data, 100, out + n, max - n);
    return n;
}

static void test_encode_cmd(void)
{
    uint8_t out[32];
    const uint8_t d1[] = { 0x0D, 0x00, 0x03 };
    const uint8_t e1[] = { 0xC0, 0x16, 0x0D, 0x00, 0x03, 0xC0 };
    CHECK(kiss_encode_cmd(0x16, d1, sizeof d1, out, sizeof out) == sizeof e1);
    CHECK(memcmp(out, e1, sizeof e1) == 0);
    const uint8_t d2[] = { 0xC0, 0xDB, 0x01 };
    const uint8_t e2[] = { 0xC0, 0x06, 0xDB, 0xDC, 0xDB, 0xDD, 0x01, 0xC0 };
    CHECK(kiss_encode_cmd(0x06, d2, sizeof d2, out, sizeof out) == sizeof e2);
    CHECK(memcmp(out, e2, sizeof e2) == 0);
    CHECK(kiss_encode_cmd(0x06, d2, sizeof d2, out, sizeof e2 - 1u) == 0u);
}

static void test_roundtrip_ports(void)
{
    static rec_t r;
    kiss_dec_t d;
    uint8_t s[512];
    CHECK(KISS_PORTS == 1u);
    memset(&r, 0, sizeof r);
    size_t n = make_stream(s, sizeof s);
    kiss_dec_init(&d, on_data, &r);
    feed(&d, s, n);
    CHECK(r.n == 2);
    CHECK(r.port[0] == 0 && r.port[1] == 0);
    CHECK(r.len[0] == 100 && r.len[1] == 100);
    CHECK(r.data[0][10] == 0xC0 && r.data[0][20] == 0xDB && r.data[0][99] == 99);
    CHECK(r.data[1][0] == 0x5Au && memcmp(r.data[0] + 1, r.data[1] + 1, 99) == 0);
    CHECK(d.stats.data_frames == 2);
}

static void test_dec_byte_by_byte_and_chunks(void)
{
    static rec_t whole, chunks[3];
    const size_t step[3] = { 1, 3, 7 };
    uint8_t s[512];
    size_t n = make_stream(s, sizeof s);
    kiss_dec_t d;
    memset(&whole, 0, sizeof whole);
    kiss_dec_init(&d, on_data, &whole);
    feed(&d, s, n);
    for (int k = 0; k < 3; k++) {
        memset(&chunks[k], 0, sizeof chunks[k]);
        kiss_dec_init(&d, on_data, &chunks[k]);
        for (size_t i = 0; i < n; i += step[k]) {
            size_t m = (n - i < step[k]) ? n - i : step[k];
            feed(&d, s + i, m);
        }
        CHECK(memcmp(&chunks[k], &whole, sizeof whole) == 0);
    }
}

static void test_dec_garbage_before_sync(void)
{
    static rec_t r;
    kiss_dec_t d;
    memset(&r, 0, sizeof r);
    kiss_dec_init(&d, on_data, &r);
    FEED(&d, 0x41, 0x42, 0xC0, 0x00, 0x55, 0xC0);
    CHECK(r.n == 1);
    CHECK(r.len[0] == 1 && r.data[0][0] == 0x55);
}

/* A frame cut off by a USB reconnect must not be completed by the next FEND. */
static void test_dec_resync_drops_partial(void)
{
    static rec_t r;
    kiss_dec_t d;
    memset(&r, 0, sizeof r);
    kiss_dec_init(&d, on_data, &r);
    FEED(&d, 0xC0, 0x00, 0x11, 0x22); /* partial data frame */
    kiss_dec_resync(&d);
    FEED(&d, 0xC0, 0x00, 0x55, 0xC0); /* the host starts afresh */
    CHECK(r.n == 1);
    CHECK(r.len[0] == 1 && r.data[0][0] == 0x55);
    CHECK(d.stats.data_frames == 1);
}

static void test_dec_back_to_back_fend(void)
{
    static rec_t r;
    kiss_dec_t d;
    memset(&r, 0, sizeof r);
    kiss_dec_init(&d, on_data, &r);
    FEED(&d, 0xC0, 0xC0, 0xC0, 0x00, 0x55, 0xC0, 0xC0);
    CHECK(r.n == 1);
    CHECK(d.stats.data_frames == 1);
    CHECK(d.stats.param_frames == 0 && d.stats.ignored == 0 && d.stats.too_long == 0);
    CHECK(d.stats.bad_escape == 0 && d.stats.no_value == 0);
}

static void check_defaults(const kiss_params_t *p)
{
    CHECK(p->txdelay == 50);
    CHECK(p->persist == 63);
    CHECK(p->slot_time == 10);
    CHECK(p->txtail == 0);
    CHECK(p->full_duplex == 0);
}

static void test_dec_defaults(void)
{
    kiss_dec_t d;
    kiss_dec_init(&d, on_data, NULL);
    check_defaults(&d.params[0]);
}

static void test_dec_params(void)
{
    static rec_t r;
    kiss_dec_t d;
    memset(&r, 0, sizeof r);
    kiss_dec_init(&d, on_data, &r);
    FEED(&d, 0xC0, 0x01, 0x1E, 0xC0);
    FEED(&d, 0xC0, 0x02, 0x80, 0xC0);
    FEED(&d, 0xC0, 0x03, 0x05, 0xC0);
    FEED(&d, 0xC0, 0x04, 0x02, 0xC0);
    FEED(&d, 0xC0, 0x05, 0x01, 0xC0);
    /* Port 1 parameter frames must be ignored (KISS_PORTS == 1). */
    FEED(&d, 0xC0, 0x11, 0x99, 0xC0);
    CHECK(r.n == 0);
    CHECK(d.params[0].txdelay == 30);
    CHECK(d.params[0].persist == 128);
    CHECK(d.params[0].slot_time == 5);
    CHECK(d.params[0].txtail == 2);
    CHECK(d.params[0].full_duplex == 1);
    CHECK(d.stats.param_frames == 5);
    CHECK(d.stats.ignored == 1);
}

static void test_dec_ignored(void)
{
    static rec_t r;
    kiss_dec_t d;
    memset(&r, 0, sizeof r);
    kiss_dec_init(&d, on_data, &r);
    FEED(&d, 0xC0, 0xFF, 0xC0);
    FEED(&d, 0xC0, 0x10, 0x55, 0xC0); /* port 1 data */
    FEED(&d, 0xC0, 0x20, 0x55, 0xC0); /* port 2 data */
    FEED(&d, 0xC0, 0x00, 0xC0);
    FEED(&d, 0xC0, 0x09, 0x01, 0xC0);
    CHECK(r.n == 0);
    CHECK(d.stats.ignored == 5);
    check_defaults(&d.params[0]);
}

static void test_dec_no_value(void)
{
    kiss_dec_t d;
    kiss_dec_init(&d, on_data, NULL);
    FEED(&d, 0xC0, 0x01, 0xC0);
    CHECK(d.stats.no_value == 1);
    CHECK(d.params[0].txdelay == 50);
}

static void test_dec_bad_escape(void)
{
    static rec_t r;
    kiss_dec_t d;
    memset(&r, 0, sizeof r);
    kiss_dec_init(&d, on_data, &r);
    FEED(&d, 0xC0, 0x00, 0x55, 0xDB, 0x41, 0x56, 0xC0, 0x00, 0x57, 0xC0);
    CHECK(d.stats.bad_escape == 1);
    CHECK(r.n == 1);
    CHECK(r.len[0] == 1 && r.data[0][0] == 0x57);
}

static void test_dec_fesc_fend(void)
{
    static rec_t r;
    kiss_dec_t d;
    memset(&r, 0, sizeof r);
    kiss_dec_init(&d, on_data, &r);
    FEED(&d, 0xC0, 0x00, 0x55, 0xDB, 0xC0, 0x00, 0x57, 0xC0);
    CHECK(d.stats.bad_escape == 1);
    CHECK(r.n == 1);
    CHECK(r.len[0] == 1 && r.data[0][0] == 0x57);
}

static void feed_data_frame(kiss_dec_t *d, size_t len)
{
    const uint8_t head[2] = { 0xC0, 0x00 };
    const uint8_t end = 0xC0;
    feed(d, head, 2);
    for (size_t i = 0; i < len; i++) {
        uint8_t b = (uint8_t)(i & 0x7F);
        feed(d, &b, 1);
    }
    feed(d, &end, 1);
}

static void test_dec_max_and_too_long(void)
{
    static rec_t r;
    kiss_dec_t d;
    memset(&r, 0, sizeof r);
    kiss_dec_init(&d, on_data, &r);
    feed_data_frame(&d, 338);
    CHECK(r.n == 1 && r.len[0] == 338);
    feed_data_frame(&d, 339);
    CHECK(r.n == 1);
    CHECK(d.stats.too_long == 1);
    FEED(&d, 0xC0, 0x00, 0x57, 0xC0);
    CHECK(r.n == 2 && r.len[1] == 1 && r.data[1][0] == 0x57);
}

static void test_dec_max_escaped(void)
{
    static rec_t r;
    static uint8_t data[KISS_MAX_DATA];
    static uint8_t s[KISS_ENC_MAX];
    kiss_dec_t d;
    memset(&r, 0, sizeof r);
    memset(data, 0xC0, sizeof data);
    size_t n = kiss_encode(0, data, KISS_MAX_DATA, s, sizeof s);
    kiss_dec_init(&d, on_data, &r);
    feed(&d, s, n);
    CHECK(r.n == 1 && r.len[0] == 338);
    CHECK(r.data[0][0] == 0xC0 && r.data[0][337] == 0xC0);
    CHECK(d.stats.too_long == 0);
}

typedef struct {
    int n;
    uint8_t port;
    size_t len;
    uint8_t first;
} hw_rec_t;

static void on_hw(void *ctx, uint8_t port, const uint8_t *data, size_t len)
{
    hw_rec_t *h = ctx;
    h->n++;
    h->port = port;
    h->len = len;
    h->first = data[0];
}

static void test_dec_sethw(void)
{
    hw_rec_t h = { 0 };
    kiss_dec_t d;
    kiss_dec_init(&d, on_data, NULL);
    kiss_dec_set_hw(&d, on_hw, &h);
    FEED(&d, 0xC0, 0x06, 0x03, 0xC0);
    CHECK(h.n == 1 && h.port == 0 && h.len == 1 && h.first == 3);
    CHECK(d.stats.hw_frames == 1);
    FEED(&d, 0xC0, 0x16, 0x03, 0xC0); /* port 1 SetHardware ignored */
    CHECK(h.n == 1 && d.stats.ignored == 1);
    FEED(&d, 0xC0, 0x06, 0xC0);
    CHECK(d.stats.no_value == 1);
    CHECK(h.n == 1);

    kiss_dec_init(&d, on_data, NULL); /* no hardware callback */
    FEED(&d, 0xC0, 0x06, 0x01, 0xC0);
    CHECK(d.stats.hw_frames == 1);
}

int main(void)
{
    test_dec_sethw();
    test_enc_plain();
    test_enc_escapes();
    test_enc_worst_case();
    test_encode_cmd();
    test_roundtrip_ports();
    test_dec_byte_by_byte_and_chunks();
    test_dec_garbage_before_sync();
    test_dec_resync_drops_partial();
    test_dec_back_to_back_fend();
    test_dec_defaults();
    test_dec_params();
    test_dec_ignored();
    test_dec_no_value();
    test_dec_bad_escape();
    test_dec_fesc_fend();
    test_dec_max_and_too_long();
    test_dec_max_escaped();
    if (g_failures) {
        printf("%d check(s) failed\n", g_failures);
        return EXIT_FAILURE;
    }
    printf("all kiss tests passed\n");
    return EXIT_SUCCESS;
}
