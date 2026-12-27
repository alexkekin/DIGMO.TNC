/* PC unit tests for app/modem/decim4. */
#include "decim4.h"
#include "test_util.h"

#include <string.h>

#define FS 48000.0f
#define AMP 10000.0f
#define PI_F 3.14159265f

static void gen_tone(int16_t *x, size_t n, float hz)
{
    for (size_t i = 0; i < n; i++) {
        float ph = 2.0f * PI_F * fmodf(hz * (float)i / FS, 1.0f);
        x[i] = (int16_t)lrintf(AMP * sinf(ph));
    }
}

static float rms(const int16_t *x, size_t n)
{
    float s = 0.0f;
    for (size_t i = 0; i < n; i++) {
        s += (float)x[i] * (float)x[i];
    }
    return sqrtf(s / (float)n);
}

/* RMS ratio in dB between decimated and input signal, skipping the filter start-up. */
static float gain_db(float hz)
{
    enum { N = 9600 };
    static int16_t in[N], out[N / 4];
    decim4_t d;
    decim4_init(&d);
    gen_tone(in, N, hz);
    size_t m = decim4_process(&d, in, N, out);
    CHECK_EQ_INT(m, N / 4);
    const size_t skip = 50;
    return 20.0f * log10f(rms(out + skip, m - skip) / rms(in + 4 * skip, N - 4 * skip));
}

static void test_passband_flat(void)
{
    const float tones[] = { 1550, 1600, 1700, 1800, 1850 };
    for (size_t i = 0; i < sizeof tones / sizeof tones[0]; i++) {
        float g = gain_db(tones[i]);
        if (fabsf(g) > 1.0f) {
            printf("passband %.0f Hz: %.3f dB\n", (double)tones[i], (double)g);
        }
        CHECK(fabsf(g) <= 1.0f);
    }
}

static void test_alias_rejection(void)
{
    const float tones[] = { 10000, 10500, 13500, 14000, 22000, 22500, 25500, 26000 };
    for (size_t i = 0; i < sizeof tones / sizeof tones[0]; i++) {
        float g = gain_db(tones[i]);
        if (g > -40.0f) {
            printf("alias %.0f Hz: %.3f dB\n", (double)tones[i], (double)g);
        }
        CHECK(g <= -40.0f);
    }
}

static void test_block_sizes(void)
{
    enum { N = 48000 };
    static int16_t in[N], ref[N / 4], got[N / 4];
    for (size_t i = 0; i < N; i++) {   /* two tones plus noise-like content */
        in[i] = (int16_t)((rng_u32() & 0x3FFF) - 0x2000);
    }
    decim4_t d;
    decim4_init(&d);
    size_t nref = decim4_process(&d, in, N, ref);
    CHECK_EQ_INT(nref, N / 4);

    const size_t blocks[] = { 1, 3, 7, 48, 4096 };
    for (size_t b = 0; b < sizeof blocks / sizeof blocks[0]; b++) {
        decim4_init(&d);
        memset(got, 0, sizeof got);
        size_t total = 0;
        for (size_t pos = 0; pos < N;) {
            size_t n = blocks[b] < N - pos ? blocks[b] : N - pos;
            total += decim4_process(&d, in + pos, n, got + total);
            pos += n;
        }
        CHECK_EQ_INT(total, nref);
        CHECK(memcmp(ref, got, nref * sizeof ref[0]) == 0);
    }
}

static void test_dc_and_clip(void)
{
    enum { N = 1000 };
    int16_t in[N], out[N / 4];
    for (int i = 0; i < N; i++) {
        in[i] = 32767;
    }
    decim4_t d;
    decim4_init(&d);
    size_t m = decim4_process(&d, in, N, out);
    CHECK_EQ_INT(m, N / 4);
    for (size_t i = 20; i < m; i++) {
        CHECK(out[i] >= 30000);
    }
    for (int i = 0; i < N; i++) {
        in[i] = -32768;
    }
    decim4_init(&d);
    m = decim4_process(&d, in, N, out);
    for (size_t i = 20; i < m; i++) {
        CHECK(out[i] <= -30000);
    }
}

int main(void)
{
    rng_seed(7);
    test_passband_flat();
    test_alias_rejection();
    test_block_sizes();
    test_dc_and_clip();
    return test_summary("test_decim4");
}
