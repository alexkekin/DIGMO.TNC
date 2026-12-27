/* PC unit tests for app/kiss/kiss_reply. */
#include "kiss_reply.h"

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

static void test_reply_two_frames(void)
{
    static kiss_reply_t r;
    kiss_reply_init(&r);
    const uint8_t a[] = { 0x20, 0x2A };
    const uint8_t b[] = { 0x0D, 0x00, 0x02 };
    const uint8_t e[] = { 0xC0, 0x06, 0x20, 0x2A, 0xC0, 0xC0, 0x16, 0x0D, 0x00, 0x02, 0xC0 };
    CHECK(kiss_reply_add(&r, 0, a, sizeof a));
    CHECK(kiss_reply_add(&r, 1, b, sizeof b));
    CHECK(r.len == sizeof e);
    CHECK(memcmp(r.buf, e, sizeof e) == 0);
    CHECK(r.dropped == 0u);
}

static void test_reply_overflow_whole_frames(void)
{
    static kiss_reply_t r;
    kiss_reply_init(&r);
    uint8_t d[40];
    for (unsigned i = 0; i < sizeof d; i++) {
        d[i] = (uint8_t)(i % 2u ? 0xC0u : 0x41u); /* half the bytes need escaping */
    }
    unsigned ok = 0, refused = 0;
    for (unsigned i = 0; i < 40u; i++) {
        if (kiss_reply_add(&r, 0, d, sizeof d)) {
            ok++;
        } else {
            refused++;
        }
        CHECK(r.len <= KISS_REPLY_MAX);
        CHECK(r.len == 0u || r.buf[r.len - 1u] == 0xC0u);
    }
    CHECK(ok > 0u && refused > 0u);
    CHECK(r.dropped == refused);
    CHECK(r.len == ok * (2u + 1u + 40u + 20u)); /* FENDs, cmd, data, one FESC per 0xC0 */
    kiss_reply_clear(&r);
    CHECK(r.len == 0u);
    CHECK(r.dropped == refused);
    CHECK(kiss_reply_add(&r, 0, d, sizeof d));
}

int main(void)
{
    test_reply_two_frames();
    test_reply_overflow_whole_frames();
    if (g_failures) {
        printf("%d check(s) failed\n", g_failures);
        return EXIT_FAILURE;
    }
    printf("all kiss_reply tests passed\n");
    return EXIT_SUCCESS;
}
