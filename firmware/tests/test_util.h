/* Minimal assertion helpers and deterministic RNG shared by the PC unit tests. */
#ifndef TEST_UTIL_H
#define TEST_UTIL_H

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

static int g_failures __attribute__((unused));

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            printf("%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond);  \
            g_failures++;                                                    \
        }                                                                    \
    } while (0)

#define CHECK_EQ_INT(a, b)                                                           \
    do {                                                                             \
        long long va_ = (long long)(a), vb_ = (long long)(b);                        \
        if (va_ != vb_) {                                                            \
            printf("%s:%d: CHECK failed: %s == %s (%lld != %lld)\n", __FILE__,       \
                   __LINE__, #a, #b, va_, vb_);                                      \
            g_failures++;                                                            \
        }                                                                            \
    } while (0)

static inline int test_summary(const char *name)
{
    if (g_failures != 0) {
        printf("%s: %d failure(s)\n", name, g_failures);
        return EXIT_FAILURE;
    }
    printf("%s: all passed\n", name);
    return EXIT_SUCCESS;
}

/* xorshift32, deterministic across platforms */
static uint32_t g_rng __attribute__((unused)) = 0x12345678u;

static inline void rng_seed(uint32_t s) { g_rng = s ? s : 1u; }

static inline uint32_t rng_u32(void)
{
    uint32_t x = g_rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return g_rng = x;
}

static inline float rng_uniform(void) { return (float)((rng_u32() >> 8) + 1u) / 16777217.0f; }

static inline float rng_gauss(void)
{
    float u1 = rng_uniform(), u2 = rng_uniform();
    return sqrtf(-2.0f * logf(u1)) * cosf(6.28318531f * u2);
}

#endif /* TEST_UTIL_H */
