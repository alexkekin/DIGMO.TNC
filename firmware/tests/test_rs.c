/* Unit tests for the GF(2^8) Reed-Solomon codec (FX.25 parameters: 0x11D, FCR=1, prim=1). */
#include "rs.h"
#include "test_util.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

static uint32_t rng_state = 0x12345678u;

static uint8_t rng_byte(void)
{
    uint32_t x = rng_state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    rng_state = x;
    return (uint8_t)(x & 0xFFu);
}

static void test_roundtrip_all_fx25_sizes(void)
{
    static const struct {
        size_t n;
        size_t k;
        size_t nroots;
    } cases[] = {
        { 255, 239, 16 }, { 144, 128, 16 }, { 80, 64, 16 },  { 48, 32, 16 },
        { 255, 223, 32 }, { 160, 128, 32 }, { 96, 64, 32 },  { 64, 32, 32 },
        { 255, 191, 64 }, { 192, 128, 64 }, { 128, 64, 64 },
    };
    rs_scratch_t scratch;
    for (size_t c = 0; c < sizeof(cases) / sizeof(cases[0]); c++) {
        uint8_t cw[RS_MAX_N];
        uint8_t orig[RS_MAX_N];
        for (size_t i = 0; i < cases[c].k; i++) {
            cw[i] = (uint8_t)(i * 37u + c * 13u + 0x5Au);
        }
        rs_encode(cw, cases[c].k, cases[c].nroots, cw + cases[c].k);
        memcpy(orig, cw, cases[c].n);

        /* Zero-error fast path. */
        int ret = rs_decode(cw, cases[c].n, cases[c].nroots, &scratch);
        CHECK_EQ_INT(ret, 0);
        CHECK(memcmp(cw, orig, cases[c].n) == 0);

        /* Inject exactly t = nroots / 2 errors across data and parity. */
        size_t t = cases[c].nroots / 2u;
        for (size_t e = 0; e < t; e++) {
            size_t pos = (e * 3u + c) % cases[c].n;
            /* Ensure unique positions by stepping if needed. */
            uint8_t delta = (uint8_t)(1u + (e * 17u + 3u) % 255u);
            cw[pos] ^= delta;
        }
        /* Recompute exact number of distinct modified positions. */
        int expected_errs = 0;
        for (size_t i = 0; i < cases[c].n; i++) {
            if (cw[i] != orig[i]) {
                expected_errs++;
            }
        }
        CHECK(expected_errs <= (int)t);

        ret = rs_decode(cw, cases[c].n, cases[c].nroots, &scratch);
        CHECK_EQ_INT(ret, expected_errs);
        CHECK(memcmp(cw, orig, cases[c].n) == 0);
    }
}

static void test_max_errors_and_uncorrectable(void)
{
    static const struct {
        size_t n;
        size_t k;
        size_t nroots;
    } cases[] = {
        { 48, 32, 16 },
        { 255, 239, 16 },
        { 64, 32, 32 },
        { 255, 223, 32 },
        { 128, 64, 64 },
        { 255, 191, 64 },
    };
    rs_scratch_t scratch;
    for (size_t c = 0; c < sizeof(cases) / sizeof(cases[0]); c++) {
        uint8_t cw[RS_MAX_N];
        uint8_t orig[RS_MAX_N];
        for (size_t i = 0; i < cases[c].k; i++) {
            cw[i] = rng_byte();
        }
        rs_encode(cw, cases[c].k, cases[c].nroots, cw + cases[c].k);
        memcpy(orig, cw, cases[c].n);

        size_t t = cases[c].nroots / 2u;
        /* Distinct error positions covering start, middle, and parity end. */
        for (size_t e = 0; e < t; e++) {
            size_t pos = (e == t - 1u) ? (cases[c].n - 1u) : e;
            cw[pos] ^= (uint8_t)(0xA5u ^ (e + 1u));
        }
        int ret = rs_decode(cw, cases[c].n, cases[c].nroots, &scratch);
        CHECK_EQ_INT(ret, (int)t);
        CHECK(memcmp(cw, orig, cases[c].n) == 0);

        /* t + 1 errors must fail (return -1) and leave codeword unchanged. */
        for (size_t e = 0; e < t + 1u; e++) {
            size_t pos = (e * 2u) % cases[c].n;
            cw[pos] ^= (uint8_t)(0x3Cu + e);
        }
        uint8_t broken[RS_MAX_N];
        memcpy(broken, cw, cases[c].n);
        ret = rs_decode(cw, cases[c].n, cases[c].nroots, &scratch);
        CHECK_EQ_INT(ret, -1);
        CHECK(memcmp(cw, broken, cases[c].n) == 0);
    }
}

static void test_invalid_args_and_shortened_padding_reject(void)
{
    rs_scratch_t scratch;
    uint8_t cw[RS_MAX_N];
    memset(cw, 0, sizeof cw);

    CHECK_EQ_INT(rs_decode(cw, 48, 12, &scratch), -1);  /* bad nroots */
    CHECK_EQ_INT(rs_decode(cw, 16, 16, &scratch), -1);  /* n <= nroots */
    CHECK_EQ_INT(rs_decode(cw, 15, 16, &scratch), -1);  /* n < nroots */
    CHECK_EQ_INT(rs_decode(cw, 256, 16, &scratch), -1); /* n > 255 */

    /* Corrupt a shortened (48, 32) codeword heavily across pseudo-random trials:
     * must never crash or write out of bounds (ASan/UBSan). */
    for (int trial = 0; trial < 200; trial++) {
        for (size_t i = 0; i < 48; i++) {
            cw[i] = rng_byte();
        }
        int r = rs_decode(cw, 48, 16, &scratch);
        CHECK(r == -1 || (r >= 0 && r <= 8));
    }
}

int main(void)
{
    test_roundtrip_all_fx25_sizes();
    test_max_errors_and_uncorrectable();
    test_invalid_args_and_shortened_padding_reject();
    return test_summary("test_rs");
}
