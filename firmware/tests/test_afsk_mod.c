/* PC unit tests for app/modem/afsk_sine and afsk_mod. */
#include "afsk_mod.h"
#include "afsk_sine.h"
#include "test_util.h"

#include <math.h>
#include <string.h>

#define MAXS 60000
static int16_t g_buf[MAXS];

static void set_bit(uint8_t *bits, size_t i, int v)
{
    if (v) {
        bits[i >> 3] |= (uint8_t)(1u << (i & 7));
    } else {
        bits[i >> 3] &= (uint8_t)~(1u << (i & 7));
    }
}

/* Run a whole stream through afsk_mod_fill in odd-sized chunks. */
static size_t render(afsk_mod_t *m, int16_t *out, size_t cap)
{
    size_t total = 0;
    for (;;) {
        size_t want = 37;
        if (total + want > cap) {
            want = cap - total;
        }
        size_t got = afsk_mod_fill(m, out + total, want);
        total += got;
        if (got < want) {
            break;
        }
    }
    return total;
}

/* Frequency from rising zero crossings (linear interpolation) in x[from..to). */
static float zc_freq(const int16_t *x, size_t from, size_t to, float fs)
{
    int n = 0;
    double first = 0.0, last = 0.0;
    for (size_t i = from + 1; i < to; i++) {
        if (x[i - 1] < 0 && x[i] >= 0) {
            double pos = (double)(i - 1) + (double)(-x[i - 1]) / (double)(x[i] - x[i - 1]);
            if (n == 0) {
                first = pos;
            }
            last = pos;
            n++;
        }
    }
    if (n < 2) {
        return 0.0f;
    }
    return (float)((n - 1) * (double)fs / (last - first));
}

static void test_sine_table(void)
{
    CHECK(afsk_sine_table[0] == 0.0f);
    CHECK(afsk_sine_table[64] == 1.0f);
    CHECK(fabsf(afsk_sine_table[128]) < 1e-6f);
    for (uint32_t i = 0; i < 256; i++) {
        uint32_t ph = i << 24;
        float s = afsk_sin(ph), c = afsk_cos(ph);
        float e = s * s + c * c;
        CHECK(e >= 1.0f - 1e-6f && e <= 1.0f + 1e-6f);
    }
}

static void test_mark_tone_frequency(void)
{
    afsk_mod_t m;
    afsk_mod_cfg_t cfg = AFSK_MOD_CFG_DEFAULT(48000.0f);
    uint8_t bits[150];
    memset(bits, 0xFF, sizeof bits);
    afsk_mod_init(&m, &cfg);
    afsk_mod_start(&m, bits, 1200);
    size_t n = render(&m, g_buf, MAXS);
    CHECK_EQ_INT(n, 48000);
    float f = zc_freq(g_buf, 0, n, 48000.0f);
    CHECK(fabsf(f - 1200.0f) <= 2.0f);
}

static void test_space_tone_frequency(void)
{
    afsk_mod_t m;
    afsk_mod_cfg_t cfg = AFSK_MOD_CFG_DEFAULT(48000.0f);
    uint8_t bits[150];
    memset(bits, 0xFF, sizeof bits);
    set_bit(bits, 0, 0);
    afsk_mod_init(&m, &cfg);
    afsk_mod_start(&m, bits, 1200);
    size_t n = render(&m, g_buf, MAXS);
    float f = zc_freq(g_buf, 0, n, 48000.0f);
    CHECK(fabsf(f - 2200.0f) <= 3.0f);
}

static void test_sample_count(void)
{
    uint8_t bits[130];
    memset(bits, 0xAA, sizeof bits);
    afsk_mod_t m;
    afsk_mod_cfg_t cfg = AFSK_MOD_CFG_DEFAULT(48000.0f);
    afsk_mod_init(&m, &cfg);
    CHECK(!afsk_mod_busy(&m));
    afsk_mod_start(&m, bits, 1000);
    CHECK(afsk_mod_busy(&m));
    size_t n = render(&m, g_buf, MAXS);
    CHECK_EQ_INT(n, 40000);
    CHECK_EQ_INT(afsk_mod_fill(&m, g_buf, 10), 0);
    CHECK(!afsk_mod_busy(&m));

    cfg = (afsk_mod_cfg_t)AFSK_MOD_CFG_DEFAULT(44100.0f);
    afsk_mod_init(&m, &cfg);
    afsk_mod_start(&m, bits, 1000);
    n = render(&m, g_buf, MAXS);
    CHECK(n >= 36749 && n <= 36751);
    CHECK(!afsk_mod_busy(&m));
}

static void test_phase_continuity(void)
{
    uint8_t bits[130];
    rng_seed(777);
    memset(bits, 0, sizeof bits);
    for (size_t i = 0; i < 1000; i++) {
        set_bit(bits, i, (int)(rng_u32() & 1u));
    }
    afsk_mod_t m;
    afsk_mod_cfg_t cfg = AFSK_MOD_CFG_DEFAULT(48000.0f);
    afsk_mod_init(&m, &cfg);
    afsk_mod_start(&m, bits, 1000);
    size_t n = render(&m, g_buf, MAXS);
    float limit = 1.05f * cfg.amplitude * 6.2831853f * 2200.0f / 48000.0f;
    float worst = 0.0f;
    for (size_t i = 1; i < n; i++) {
        float d = fabsf((float)g_buf[i] - (float)g_buf[i - 1]);
        if (d > worst) {
            worst = d;
        }
    }
    CHECK(worst <= limit);
}

static void test_amplitude_and_space_gain(void)
{
    uint8_t bits[130];
    afsk_mod_t m;
    afsk_mod_cfg_t cfg = AFSK_MOD_CFG_DEFAULT(48000.0f);
    rng_seed(99);
    for (size_t i = 0; i < 1000; i++) {
        set_bit(bits, i, (int)(rng_u32() & 1u));
    }
    afsk_mod_init(&m, &cfg);
    afsk_mod_start(&m, bits, 1000);
    size_t n = render(&m, g_buf, MAXS);
    int peak = 0;
    for (size_t i = 0; i < n; i++) {
        int a = abs(g_buf[i]);
        if (a > peak) {
            peak = a;
        }
    }
    CHECK(peak <= (int)cfg.amplitude);
    CHECK(peak >= (int)(0.95f * cfg.amplitude));

    /* held space with half gain */
    memset(bits, 0xFF, sizeof bits);
    set_bit(bits, 0, 0);
    cfg.space_gain = 0.5f;
    afsk_mod_init(&m, &cfg);
    afsk_mod_start(&m, bits, 200);
    n = render(&m, g_buf, MAXS);
    peak = 0;
    for (size_t i = 0; i < n; i++) {
        int a = abs(g_buf[i]);
        if (a > peak) {
            peak = a;
        }
    }
    CHECK(fabsf((float)peak - 0.5f * cfg.amplitude) <= 0.03f * 0.5f * cfg.amplitude);
}

static void test_baud_offset(void)
{
    uint8_t bits[130];
    memset(bits, 0xAA, sizeof bits);
    afsk_mod_t m;
    afsk_mod_cfg_t cfg = AFSK_MOD_CFG_DEFAULT(48000.0f);
    cfg.baud = 1212.0f;
    afsk_mod_init(&m, &cfg);
    afsk_mod_start(&m, bits, 1000);
    size_t n = render(&m, g_buf, MAXS);
    long expect = lroundf(1000.0f * 48000.0f / 1212.0f);
    CHECK(labs((long)n - expect) <= 1);
}

/* A stream split into segments with afsk_mod_continue equals the same bits started at once. */
static void check_continue(const afsk_mod_cfg_t *cfg)
{
    static int16_t ref[40000], split[40000];
    uint8_t ab[8] = { 0x7E, 0x7E, 0x7E, 0x00, 0x00, 0x00, 0x00, 0x00 };
    const uint8_t a[3] = { 0x7E, 0x7E, 0x7E };
    const uint8_t b[5] = { 0xA5, 0x0F, 0x3C, 0x81, 0x66 };
    for (size_t i = 0; i < 40; i++) {
        set_bit(ab, 24 + i, (b[i >> 3] >> (i & 7)) & 1);
    }
    afsk_mod_t m;
    afsk_mod_init(&m, cfg);
    afsk_mod_start(&m, ab, 64);
    size_t nref = render(&m, ref, 40000);

    afsk_mod_init(&m, cfg);
    afsk_mod_start(&m, a, 24);
    size_t n = render(&m, split, 40000);
    afsk_mod_continue(&m, b, 40);
    n += render(&m, split + n, 40000 - n);

    CHECK_EQ_INT(n, nref);
    CHECK(memcmp(ref, split, nref * sizeof ref[0]) == 0);
}

static void test_continue_matches_single_stream(void)
{
    const afsk_mod_cfg_t c1200 = AFSK_MOD_CFG_DEFAULT(48000.0f);
    const afsk_mod_cfg_t c300 = AFSK_MOD_CFG_300(48000.0f);
    check_continue(&c1200);
    check_continue(&c300);
}

int main(void)
{
    test_continue_matches_single_stream();
    test_sine_table();
    test_mark_tone_frequency();
    test_space_tone_frequency();
    test_sample_count();
    test_phase_continuity();
    test_amplitude_and_space_gain();
    test_baud_offset();
    return test_summary("test_afsk_mod");
}
