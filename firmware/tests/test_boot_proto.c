/* PC unit tests for app/boot/boot_proto (framing and decoder). */
#include "boot_proto.h"

#include <stdio.h>
#include <string.h>

static int g_failures;

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            printf("%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond);  \
            g_failures++;                                                    \
        }                                                                    \
    } while (0)

static boot_dec_t g_dec;
static uint8_t g_out[BOOT_MAX_PAYLOAD + 16];

/* Feeds all bytes; returns the last decoder result. */
static int feed(const uint8_t *p, size_t n)
{
    int r = 0;
    for (size_t i = 0; i < n; i++) {
        r = boot_dec_byte(&g_dec, p[i]);
        if (i + 1 < n) {
            CHECK(r == 0);
        }
    }
    return r;
}

static void test_roundtrip(void)
{
    boot_dec_init(&g_dec);
    size_t n = boot_frame_encode(BOOT_CMD_HELLO, NULL, 0, g_out, sizeof g_out);
    CHECK(n == 7);
    CHECK(feed(g_out, n) == 1);
    CHECK(g_dec.cmd == BOOT_CMD_HELLO && g_dec.len == 0);

    uint8_t data[1028];
    for (unsigned i = 0; i < sizeof data; i++) {
        data[i] = (uint8_t)(i * 5u + 1u);
    }
    n = boot_frame_encode(BOOT_CMD_WRITE, data, sizeof data, g_out, sizeof g_out);
    CHECK(n == sizeof data + 7);
    CHECK(feed(g_out, n) == 1);
    CHECK(g_dec.cmd == BOOT_CMD_WRITE && g_dec.len == sizeof data);
    CHECK(memcmp(g_dec.buf, data, sizeof data) == 0);
    CHECK(boot_frame_encode(BOOT_CMD_WRITE, data, sizeof data, g_out, 100) == 0);
}

static void test_bad_crc_resyncs(void)
{
    boot_dec_init(&g_dec);
    uint8_t p[3] = {1, 2, 3};
    uint8_t bad[32], good[32];
    size_t nb = boot_frame_encode(BOOT_CMD_ERASE, p, 3, bad, sizeof bad);
    size_t ng = boot_frame_encode(BOOT_CMD_VERIFY, NULL, 0, good, sizeof good);
    bad[nb - 1] ^= 0x40;
    int r = 0;
    for (size_t i = 0; i < nb; i++) {
        r = boot_dec_byte(&g_dec, bad[i]);
    }
    CHECK(r == -1);
    CHECK(g_dec.bad == 1);
    CHECK(feed(good, ng) == 1);
    CHECK(g_dec.cmd == BOOT_CMD_VERIFY);
}

static void test_oversize(void)
{
    boot_dec_init(&g_dec);
    const uint8_t hdr[] = {0x44, 0x42, BOOT_CMD_WRITE, 0xD0, 0x07}; /* len 2000 */
    int r = 0;
    for (size_t i = 0; i < sizeof hdr; i++) {
        r = boot_dec_byte(&g_dec, hdr[i]);
    }
    CHECK(r == -1);
    CHECK(g_dec.bad == 1);
    size_t n = boot_frame_encode(BOOT_CMD_RUN, NULL, 0, g_out, sizeof g_out);
    CHECK(feed(g_out, n) == 1);
}

static void test_garbage_before_sync(void)
{
    boot_dec_init(&g_dec);
    const uint8_t junk[] = {0xC0, 0x06, 0xC7, 0x01, 0xC0, 0x44, 0x44};
    for (size_t i = 0; i < sizeof junk; i++) {
        CHECK(boot_dec_byte(&g_dec, junk[i]) == 0);
    }
    /* The last junk byte was a lone 'D'; a full frame must still decode. */
    size_t n = boot_frame_encode(BOOT_CMD_HELLO, NULL, 0, g_out, sizeof g_out);
    CHECK(feed(g_out, n) == 1);
    CHECK(g_dec.cmd == BOOT_CMD_HELLO);
    CHECK(g_dec.bad == 0);
}

int main(void)
{
    test_roundtrip();
    test_bad_crc_resyncs();
    test_oversize();
    test_garbage_before_sync();
    if (g_failures) {
        printf("%d failures\n", g_failures);
        return 1;
    }
    printf("test_boot_proto: all passed\n");
    return 0;
}
