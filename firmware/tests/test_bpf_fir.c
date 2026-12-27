/* PC unit tests for app/modem/bpf_fir (1200 input band-pass). */
#include "bpf_fir.h"
#include "test_util.h"

#include <string.h>

#define PI_F 3.14159265f
#define LO 800.0f
#define HI 2600.0f

/* Output RMS / input RMS for a 3 s sine of amplitude 10000, measured over the last 2 s. */
static float gain(float fs, float hz)
{
    static bpf_fir_t f;
    CHECK(bpf_fir_init(&f, fs, bpf_fir_taps(fs, 1200.0f, 4.4f), LO, HI));
    size_t n = (size_t)(3.0f * fs), skip = (size_t)fs;
    double si = 0.0, so = 0.0;
    for (size_t i = 0; i < n; i++) {
        float ph = 2.0f * PI_F * fmodf(hz * (float)i / fs, 1.0f);
        int16_t x = (int16_t)lrintf(10000.0f * sinf(ph));
        int16_t y = bpf_fir_sample(&f, x);
        if (i >= skip) {
            si += (double)x * x;
            so += (double)y * y;
        }
    }
    return (float)sqrt(so / si);
}

static void test_taps(void)
{
    CHECK_EQ_INT(bpf_fir_taps(48000.0f, 1200.0f, 4.4f), 177);
    CHECK_EQ_INT(bpf_fir_taps(44100.0f, 1200.0f, 4.4f), 161);
    CHECK_EQ_INT(bpf_fir_taps(57600.0f, 1200.0f, 6.0f), 289);
    CHECK_EQ_INT(bpf_fir_taps(4800.0f, 1200.0f, 0.1f), 3);
}

static void test_bad_args(void)
{
    static bpf_fir_t f;
    CHECK(!bpf_fir_init(&f, 48000.0f, 2, LO, HI));
    CHECK(!bpf_fir_init(&f, 48000.0f, 4, LO, HI));
    CHECK(!bpf_fir_init(&f, 48000.0f, BPF_FIR_MAX_TAPS + 2, LO, HI));
    CHECK(!bpf_fir_init(&f, 48000.0f, 177, HI, LO));
    CHECK(!bpf_fir_init(&f, 48000.0f, 177, LO, 24000.0f));
    CHECK(!bpf_fir_init(&f, 48000.0f, 177, 0.0f, HI));
    CHECK(bpf_fir_init(&f, 57600.0f, BPF_FIR_MAX_TAPS, LO, HI));
}

static void test_response(void)
{
    static const float tones[] = { 1200.0f, 1700.0f, 2200.0f };
    float g48[3], g44[3];
    for (int k = 0; k < 3; k++) {
        g48[k] = gain(48000.0f, tones[k]);
        g44[k] = gain(44100.0f, tones[k]);
        CHECK(fabsf(g48[k] - g44[k]) < 0.02f);
    }
    printf("  48k: 1200 %.4f 1700 %.4f 2200 %.4f; 44.1k: %.4f %.4f %.4f\n", (double)g48[0],
           (double)g48[1], (double)g48[2], (double)g44[0], (double)g44[1], (double)g44[2]);
    static const float fss[] = { 48000.0f, 44100.0f };
    for (int i = 0; i < 2; i++) {
        float g1700 = gain(fss[i], 1700.0f);
        CHECK(g1700 >= 0.98f && g1700 <= 1.02f);
        CHECK(gain(fss[i], 1200.0f) > 0.85f);
        CHECK(gain(fss[i], 2200.0f) > 0.85f);
        CHECK(gain(fss[i], 100.0f) < 0.03f);
        CHECK(gain(fss[i], 6000.0f) < 0.03f);
    }
}

/* Integer taps: all N stored, symmetric, scaled by 2^shift to use the int16 range (largest
 * tap in [16384, 32767]); the padding tap is 0. */
static void test_integer_taps(void)
{
    static bpf_fir_t f;
    const unsigned ns[] = { 3u, 81u, 177u, 201u, BPF_FIR_MAX_TAPS };
    for (size_t i = 0; i < sizeof ns / sizeof ns[0]; i++) {
        unsigned n = ns[i];
        CHECK(bpf_fir_init(&f, 57600.0f, n, LO, HI));
        int big = 0;
        for (unsigned j = 0; j < n; j++) {
            CHECK(f.coef[j] == f.coef[n - 1u - j]);
            int a = abs(f.coef[j]);
            big = a > big ? a : big;
        }
        CHECK(big >= 16384 && big <= 32767);
        CHECK(f.coef[n] == 0);
        CHECK(f.shift >= 15u && f.shift <= 30u);
    }
}

/* Same output as a plain double-precision direct-form convolution with the stored taps. */
static void test_matches_reference(void)
{
    enum { N = 177, LEN = 2000 };
    static bpf_fir_t f;
    static int16_t x[LEN];
    static double h[N];
    CHECK(bpf_fir_init(&f, 48000.0f, N, LO, HI));
    for (int j = 0; j < N; j++) {
        h[j] = ldexp((double)f.coef[j], -(int)f.shift);
    }
    rng_seed(5);
    for (int i = 0; i < LEN; i++) {
        x[i] = (int16_t)((int32_t)(rng_u32() % 40001u) - 20000);
    }
    int worst = 0;
    for (int i = 0; i < LEN; i++) {
        int16_t y = bpf_fir_sample(&f, x[i]);
        double acc = 0.0;
        for (int j = 0; j < N && j <= i; j++) {
            acc += h[j] * x[i - j];
        }
        long r = lrint(acc < -32768.0 ? -32768.0 : (acc > 32767.0 ? 32767.0 : acc));
        int d = abs((int)(y - r));
        worst = d > worst ? d : worst;
    }
    CHECK(worst <= 1);
}

/* bpf_fir_block gives exactly the per-sample output, for every chunk size, both window
 * parities and across the history wrap (including full-scale input, saturation). */
static void test_block_matches_sample(void)
{
    enum { LEN = 3000 };
    static bpf_fir_t a, b;
    static int16_t x[LEN], ya[LEN], yb[LEN];
    const unsigned ns[] = { 3u, 5u, 81u, 177u, 183u, 201u };
    rng_seed(11);
    for (int i = 0; i < LEN; i++) {
        x[i] = (int16_t)(rng_u32() & 0xFFFFu);
    }
    /* runs longer than any window: every mirror pair at the rails (-32768 + -32768 halves to
     * -32768, 32767 + 32767 to 32767, mixed rails to -1) */
    for (int i = 1000; i < 1300; i++) {
        x[i] = -32768;
    }
    for (int i = 1500; i < 1800; i++) {
        x[i] = 32767;
    }
    for (int i = 2000; i < 2300; i++) {
        x[i] = (int16_t)(i % 3 ? -32768 : 32767);
    }
    for (size_t t = 0; t < sizeof ns / sizeof ns[0]; t++) {
        for (size_t chunk = 1; chunk <= 17; chunk++) {
            CHECK(bpf_fir_init(&a, 48000.0f, ns[t], LO, HI));
            CHECK(bpf_fir_init(&b, 48000.0f, ns[t], LO, HI));
            for (int i = 0; i < LEN; i++) {
                ya[i] = bpf_fir_sample(&a, x[i]);
            }
            for (size_t i = 0; i < LEN; i += chunk) {
                size_t m = LEN - i < chunk ? LEN - i : chunk;
                bpf_fir_block(&b, &x[i], &yb[i], m);
            }
            CHECK(memcmp(ya, yb, sizeof ya) == 0);
            CHECK(a.pos == b.pos && memcmp(a.hist, b.hist, sizeof a.hist) == 0);
        }
    }
}

static void test_reset(void)
{
    static bpf_fir_t f;
    CHECK(bpf_fir_init(&f, 48000.0f, 81, LO, HI));
    rng_seed(3);
    for (int i = 0; i < 500; i++) {
        (void)bpf_fir_sample(&f, (int16_t)(rng_u32() & 0x3FFF));
    }
    bpf_fir_reset(&f);
    for (int i = 0; i < 200; i++) {
        CHECK_EQ_INT(bpf_fir_sample(&f, 0), 0);
    }
}

/* On input that is a multiple of 16 (every ADC sample on the board) the filter equals the plain,
 * unfolded int64 dot product over all taps, rounded half up by 2^shift and clamped to int16. */
static void test_even_matches_unfolded(void)
{
    enum { LEN = 4000 };
    static bpf_fir_t f;
    static int16_t ring[BPF_FIR_MAX_TAPS];
    const struct { float fs; unsigned n; } cs[] = { { 48000.0f, 201u }, { 44100.0f, 183u },
                                                     { 48000.0f, 3u }, { 48000.0f, 5u } };
    for (size_t k = 0; k < sizeof cs / sizeof cs[0]; k++) {
        const unsigned n = cs[k].n;
        CHECK(bpf_fir_init(&f, cs[k].fs, n, LO, HI));
        memset(ring, 0, sizeof ring);
        rng_seed(21u + (uint32_t)k);
        int bad = 0;
        for (int i = 0; i < LEN; i++) {
            int32_t v = (int32_t)(rng_u32() % 4096u) - 2048;
            if (i % 10 == 0) {
                v = -2048;
            } else if (i % 10 == 1) {
                v = 2047;
            }
            const int16_t x = (int16_t)(v * 16);
            memmove(&ring[1], &ring[0], (n - 1u) * sizeof ring[0]); /* ring[j] = x[i - j] */
            ring[0] = x;
            int64_t acc = 0;
            for (unsigned j = 0; j < n; j++) {
                acc += (int32_t)f.coef[j] * ring[j];
            }
            int64_t r = (acc + ((int64_t)1 << (f.shift - 1u))) >> f.shift;
            r = r > 32767 ? 32767 : (r < -32768 ? -32768 : r);
            bad += bpf_fir_sample(&f, x) != (int16_t)r;
        }
        CHECK_EQ_INT(bad, 0);
    }
}

static void test_saturation(void)
{
    static bpf_fir_t f;
    CHECK(bpf_fir_init(&f, 48000.0f, 177, LO, HI));
    int hi = 0, lo = 0;
    for (int i = 0; i < 48000; i++) {
        int16_t x = (i / 14) % 2 ? 32767 : -32768; /* ~1714 Hz square */
        int16_t y = bpf_fir_sample(&f, x);
        hi += y == 32767;
        lo += y == -32768;
    }
    CHECK(hi > 0 && lo > 0); /* fundamental 4/pi above full scale: clipped, not wrapped */
}

/* The firmware's flash half-table (BPF_FIR_FIXED_48K) must match dynamic init tap-for-tap. */
static void test_fixed_48k_table(void)
{
    static bpf_fir_t f;
    CHECK(bpf_fir_init(&f, 48000.0f, BPF_FIR_48K_TAPS, 800.0f, 2600.0f));
    CHECK_EQ_INT(f.shift, BPF_FIR_48K_SHIFT);
    for (unsigned i = 0; i < BPF_FIR_48K_HALF; i++) {
        CHECK_EQ_INT(f.coef[i], bpf_fir_48k_coef[i]);
    }
    CHECK_EQ_INT(bpf_fir_48k_coef[BPF_FIR_48K_HALF], 0);
}

int main(void)
{
    test_taps();
    test_bad_args();
    test_response();
    test_integer_taps();
    test_matches_reference();
    test_block_matches_sample();
    test_even_matches_unfolded();
    test_reset();
    test_saturation();
    test_fixed_48k_table();
    return test_summary("test_bpf_fir");
}
