#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fsk9600_demod.h"
#include "fsk9600_mod.h"
#include "hdlc.h"

#define FS 48000.0f

/* Deterministic PRNG (xorshift32) + Box-Muller Gaussian noise. */
static uint32_t rng_state = 0x12345678u;

static uint32_t rng_u32(void)
{
    uint32_t x = rng_state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    rng_state = x;
    return x;
}

static float rng_uniform(void)
{
    return (float)(rng_u32() & 0xFFFFFFu) / 16777216.0f;
}

static float rng_gauss(float sigma)
{
    float u1 = rng_uniform();
    float u2 = rng_uniform();
    if (u1 < 1e-6f) {
        u1 = 1e-6f;
    }
    return sigma * sqrtf(-2.0f * logf(u1)) * cosf(6.283185307f * u2);
}

static int16_t clamp16(float v)
{
    if (v > 32767.0f) {
        return 32767;
    }
    if (v < -32768.0f) {
        return -32768;
    }
    return (int16_t)lrintf(v);
}

typedef struct {
    uint8_t last[HDLC_MAX_FRAME];
    size_t last_len;
    int good;
    int bad;
} rx_cap_t;

typedef struct {
    hdlc_rx_t hdlc;
    rx_cap_t *cap;
} chan_cap_t;

static void on_hdlc(void *ctx, const uint8_t *frame, size_t len, bool fcs_ok)
{
    chan_cap_t *c = ctx;
    if (fcs_ok) {
        c->cap->good++;
        c->cap->last_len = len;
        memcpy(c->cap->last, frame, len);
    } else {
        c->cap->bad++;
    }
}

static void on_bit(void *ctx, int bit)
{
    chan_cap_t *c = ctx;
    hdlc_rx_bit(&c->hdlc, bit);
}

static size_t encode_and_mod(const uint8_t *frame, size_t len, unsigned lead_flags,
                             unsigned tail_flags, int16_t *out, size_t max_out)
{
    uint8_t bits[600];
    size_t nbits = hdlc_tx_encode(frame, len, lead_flags, tail_flags, bits, sizeof bits * 8u);
    assert(nbits > 0u);
    assert(nbits * FSK9600_SPB <= max_out);

    fsk9600_mod_t m;
    fsk9600_mod_init(&m);
    fsk9600_mod_start(&m, bits, nbits);
    size_t n = fsk9600_mod_fill(&m, out, max_out);
    assert(n == nbits * FSK9600_SPB);
    assert(!fsk9600_mod_busy(&m));
    return n;
}

static void run_demod(const int16_t *pcm, size_t n, rx_cap_t *cap, bool *dcd_seen)
{
    memset(cap, 0, sizeof *cap);
    fsk9600_demod_t d;
    chan_cap_t ch[FSK9600_MAX_SLICERS];
    fsk9600_demod_init(&d, FS, on_bit, &ch[0]);
    for (unsigned k = 0u; k < FSK9600_MAX_SLICERS; k++) {
        ch[k].cap = cap;
        hdlc_rx_init(&ch[k].hdlc, on_hdlc, &ch[k]);
        fsk9600_demod_set_slicer_ctx(&d, k, &ch[k]);
    }
    bool saw_dcd = false;
    for (size_t i = 0u; i < n; i++) {
        fsk9600_demod_sample(&d, pcm[i]);
        if (fsk9600_demod_dcd(&d)) {
            saw_dcd = true;
        }
    }
    /* Flush filter delay with silence. */
    for (size_t i = 0u; i < 40u; i++) {
        fsk9600_demod_sample(&d, 0);
    }
    if (dcd_seen != NULL) {
        *dcd_seen = saw_dcd;
    }
}

static void test_mod_continuity_and_gain(void)
{
    uint8_t bits[16];
    for (size_t i = 0u; i < sizeof bits; i++) {
        bits[i] = (uint8_t)(0xA5u ^ (i * 19u));
    }
    int16_t whole[16 * 8 * FSK9600_SPB];
    int16_t split[16 * 8 * FSK9600_SPB];

    fsk9600_mod_t m;
    fsk9600_mod_init(&m);
    fsk9600_mod_start(&m, bits, sizeof bits * 8u);
    size_t n1 = fsk9600_mod_fill(&m, whole, sizeof whole / sizeof whole[0]);
    assert(n1 == sizeof bits * 8u * FSK9600_SPB);

    fsk9600_mod_init(&m);
    fsk9600_mod_start(&m, bits, 37u);
    size_t got = fsk9600_mod_fill(&m, split, 500u);
    assert(got == 37u * FSK9600_SPB);
    assert(!fsk9600_mod_busy(&m));
    /* Second segment starts at byte boundary (test byte-aligned split matching modem_tx). */
    fsk9600_mod_init(&m);
    fsk9600_mod_start(&m, bits, 40u);
    got = fsk9600_mod_fill(&m, split, 500u);
    assert(got == 40u * FSK9600_SPB);
    fsk9600_mod_continue(&m, bits + 5, 88u);
    got += fsk9600_mod_fill(&m, split + got, (sizeof split / sizeof split[0]) - got);
    assert(got == n1);
    assert(memcmp(whole, split, n1 * sizeof(int16_t)) == 0);

    /* Gain scaling check: half amplitude -> ~half peak. */
    int16_t half[16 * 8 * FSK9600_SPB];
    fsk9600_mod_init(&m);
    fsk9600_mod_set_amplitude(&m, 8000.0f);
    fsk9600_mod_start(&m, bits, sizeof bits * 8u);
    size_t n2 = fsk9600_mod_fill(&m, half, sizeof half / sizeof half[0]);
    assert(n2 == n1);
    int peak_full = 0, peak_half = 0;
    for (size_t i = 0u; i < n1; i++) {
        if (abs(whole[i]) > peak_full) {
            peak_full = abs(whole[i]);
        }
        if (abs(half[i]) > peak_half) {
            peak_half = abs(half[i]);
        }
    }
    assert(peak_full >= 15900 && peak_full <= 16000);
    assert(peak_half >= 7950 && peak_half <= 8000);

    /* Unscrambled ALT tone (all-zeros NRZI toggles every bit -> 4800 Hz square/sine). */
    uint8_t zeros[8];
    memset(zeros, 0, sizeof zeros);
    int16_t alt[64 * FSK9600_SPB];
    fsk9600_mod_init(&m);
    fsk9600_mod_set_scramble(&m, false);
    fsk9600_mod_start(&m, zeros, 64u);
    size_t na = fsk9600_mod_fill(&m, alt, sizeof alt / sizeof alt[0]);
    assert(na == 64u * FSK9600_SPB);
    int zc = 0;
    for (size_t i = 20u; i < na; i++) {
        if ((alt[i - 1] < 0 && alt[i] >= 0) || (alt[i - 1] >= 0 && alt[i] < 0)) {
            zc++;
        }
    }
    /* 60 bits -> 60 zero-crossings (1 per bit = 4800 Hz fundamental). */
    assert(zc >= 58 && zc <= 62);
}

static void test_clean_and_polarity(void)
{
    uint8_t frame[64];
    for (size_t i = 0u; i < sizeof frame; i++) {
        frame[i] = (uint8_t)(i * 7u + 3u);
    }
    static int16_t pcm[12000];
    size_t n = encode_and_mod(frame, sizeof frame, 12u, 4u, pcm, sizeof pcm / sizeof pcm[0]);

    rx_cap_t cap;
    bool dcd = false;
    run_demod(pcm, n, &cap, &dcd);
    assert(dcd);
    assert(cap.good >= 1);
    assert(cap.last_len == sizeof frame);
    assert(memcmp(cap.last, frame, sizeof frame) == 0);

    /* Polarity inversion: negate every sample -> must decode identically! */
    for (size_t i = 0u; i < n; i++) {
        pcm[i] = (int16_t)(-pcm[i]);
    }
    dcd = false;
    run_demod(pcm, n, &cap, &dcd);
    assert(dcd);
    assert(cap.good >= 1);
    assert(cap.last_len == sizeof frame);
    assert(memcmp(cap.last, frame, sizeof frame) == 0);
}

static void test_max_length_frame(void)
{
    uint8_t frame[338];
    for (size_t i = 0u; i < sizeof frame; i++) {
        frame[i] = (uint8_t)(i & 0xFFu);
    }
    static int16_t pcm[25000];
    size_t n = encode_and_mod(frame, sizeof frame, 16u, 6u, pcm, sizeof pcm / sizeof pcm[0]);

    rx_cap_t cap;
    run_demod(pcm, n, &cap, NULL);
    assert(cap.good >= 1);
    assert(cap.last_len == sizeof frame);
    assert(memcmp(cap.last, frame, sizeof frame) == 0);
}

static void test_clock_offset(void)
{
    uint8_t frame[100];
    for (size_t i = 0u; i < sizeof frame; i++) {
        frame[i] = (uint8_t)(0x3Cu ^ (i * 11u));
    }
    static int16_t pcm[12000];
    static int16_t resamp[12500];
    size_t n = encode_and_mod(frame, sizeof frame, 16u, 6u, pcm, sizeof pcm / sizeof pcm[0]);

    const float ppms[] = { -2000.0f, -1000.0f, +1000.0f, +2000.0f };
    for (size_t p = 0u; p < sizeof ppms / sizeof ppms[0]; p++) {
        float ratio = 1.0f + ppms[p] * 1e-6f;
        size_t out_n = (size_t)((float)(n - 1u) / ratio);
        assert(out_n < sizeof resamp / sizeof resamp[0]);
        for (size_t i = 0u; i < out_n; i++) {
            float pos = (float)i * ratio;
            size_t idx = (size_t)pos;
            float frac = pos - (float)idx;
            float v = (float)pcm[idx] * (1.0f - frac) + (float)pcm[idx + 1u] * frac;
            resamp[i] = clamp16(v);
        }
        rx_cap_t cap;
        run_demod(resamp, out_n, &cap, NULL);
        assert(cap.good >= 1);
        assert(cap.last_len == sizeof frame);
        assert(memcmp(cap.last, frame, sizeof frame) == 0);
    }
}

static void test_dc_offset_and_baseline_wander(void)
{
    uint8_t frame[80];
    for (size_t i = 0u; i < sizeof frame; i++) {
        frame[i] = (uint8_t)(i < 40u ? 0x00u : 0xFFu); /* harsh run pattern */
    }
    static int16_t pcm[12000];
    static int16_t imp[12000];
    size_t n = encode_and_mod(frame, sizeof frame, 16u, 6u, pcm, sizeof pcm / sizeof pcm[0]);

    /* 1. Large constant DC offset (+4500 counts = ~28% of signal). */
    for (size_t i = 0u; i < n; i++) {
        imp[i] = clamp16((float)pcm[i] + 4500.0f);
    }
    rx_cap_t cap;
    run_demod(imp, n, &cap, NULL);
    assert(cap.good >= 1);
    assert(cap.last_len == sizeof frame);
    assert(memcmp(cap.last, frame, sizeof frame) == 0);

    /* 2. 1st-order 20 Hz HPF simulating AC coupling baseline wander. */
    float rc_a = expf(-6.283185307f * 20.0f / FS);
    float y = 0.0f, prev_x = 0.0f;
    for (size_t i = 0u; i < n; i++) {
        float x = (float)pcm[i];
        y = rc_a * (y + x - prev_x);
        prev_x = x;
        imp[i] = clamp16(y);
    }
    run_demod(imp, n, &cap, NULL);
    assert(cap.good >= 1);
    assert(cap.last_len == sizeof frame);
    assert(memcmp(cap.last, frame, sizeof frame) == 0);
}

static void test_awgn_and_white_noise_dcd(void)
{
    /* 1. AWGN: 20 frames at sigma=2500 (~15 dB SNR) -> expect >= 18/20 decoded. */
    uint8_t frame[48];
    static int16_t pcm[8000];
    int ok_frames = 0;
    for (int f = 0; f < 20; f++) {
        for (size_t i = 0u; i < sizeof frame; i++) {
            frame[i] = (uint8_t)(rng_u32() & 0xFFu);
        }
        size_t n = encode_and_mod(frame, sizeof frame, 16u, 6u, pcm, sizeof pcm / sizeof pcm[0]);
        for (size_t i = 0u; i < n; i++) {
            pcm[i] = clamp16((float)pcm[i] + rng_gauss(2500.0f));
        }
        rx_cap_t cap;
        run_demod(pcm, n, &cap, NULL);
        if (cap.good >= 1 && cap.last_len == sizeof frame &&
            memcmp(cap.last, frame, sizeof frame) == 0) {
            ok_frames++;
        }
    }
    printf("fsk9600 AWGN (sigma=2500): %d/20 decoded\n", ok_frames);
    assert(ok_frames >= 18);

    /* 2. 2 seconds of white noise (unsquelched FM hiss): 0 false DCD, 0 false frames. */
    fsk9600_demod_t d;
    rx_cap_t cap;
    memset(&cap, 0, sizeof cap);
    chan_cap_t ch[FSK9600_MAX_SLICERS];
    fsk9600_demod_init(&d, FS, on_bit, &ch[0]);
    for (unsigned k = 0u; k < FSK9600_MAX_SLICERS; k++) {
        ch[k].cap = &cap;
        hdlc_rx_init(&ch[k].hdlc, on_hdlc, &ch[k]);
        fsk9600_demod_set_slicer_ctx(&d, k, &ch[k]);
    }
    int false_dcd = 0;
    for (int i = 0; i < 96000; i++) {
        int16_t s = clamp16(rng_gauss(5000.0f));
        fsk9600_demod_sample(&d, s);
        if (fsk9600_demod_dcd(&d)) {
            false_dcd++;
        }
    }
    printf("fsk9600 white-noise false_dcd=%d good=%d\n", false_dcd, cap.good);
    assert(false_dcd == 0);
    assert(cap.good == 0);
}

int main(void)
{
    test_mod_continuity_and_gain();
    test_clean_and_polarity();
    test_max_length_frame();
    test_clock_offset();
    test_dc_offset_and_baseline_wander();
    test_awgn_and_white_noise_dcd();
    printf("test_fsk9600: all passed\n");
    return 0;
}
