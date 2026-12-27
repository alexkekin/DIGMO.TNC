/* PC unit tests for app/modem/afsk_demod (and the tests/sim signal builder). */
#include "afsk_demod.h"
#include "crc16.h"
#include "hdlc.h"
#include "sim.h"
#include "test_util.h"

#include <string.h>

#define MAXS 250000u
#define MAX_TX_BITS 4400u
#define MAX_OUT_BITS 12000u
#define LOCK_SKIP_BITS 80u /* first 10 flags may be lost while the DPLL locks */
#define ALIGN_SEARCH 200u

static int16_t g_sig[MAXS];
static uint8_t g_dcd[MAXS];
static uint8_t g_tx[(MAX_TX_BITS + 7u) / 8u];
static uint8_t g_out[MAX_OUT_BITS];
static size_t g_nout;

static void on_bit(void *ctx, int bit)
{
    (void)ctx;
    if (g_nout < MAX_OUT_BITS) {
        g_out[g_nout] = (uint8_t)bit;
    }
    g_nout++;
}

static void set_bit(uint8_t *bits, size_t i, int v)
{
    if (v) {
        bits[i >> 3] |= (uint8_t)(1u << (i & 7));
    } else {
        bits[i >> 3] &= (uint8_t)~(1u << (i & 7));
    }
}

/* 30 flags, ndata random bits, 2 flags. Returns the total bit count. */
static size_t make_tx(size_t ndata, uint32_t seed)
{
    size_t n = 0;
    rng_seed(seed);
    for (unsigned f = 0; f < 30; f++) {
        for (unsigned b = 0; b < 8; b++) {
            set_bit(g_tx, n++, (HDLC_FLAG >> b) & 1u);
        }
    }
    for (size_t i = 0; i < ndata; i++) {
        set_bit(g_tx, n++, (int)(rng_u32() & 1u));
    }
    for (unsigned f = 0; f < 2; f++) {
        for (unsigned b = 0; b < 8; b++) {
            set_bit(g_tx, n++, (HDLC_FLAG >> b) & 1u);
        }
    }
    return n;
}

/* Feed g_sig[0..n) through a fresh demodulator, log DCD per sample. Output bits
 * produced before sample reset_at are discarded. */
static void run_demod_cfg(const afsk_demod_cfg_t *cfg, size_t n, size_t reset_at)
{
    static afsk_demod_t d;
    afsk_demod_init(&d, cfg, on_bit, NULL);
    g_nout = 0;
    for (size_t i = 0; i < n; i++) {
        if (i == reset_at) {
            g_nout = 0;
        }
        afsk_demod_sample(&d, g_sig[i]);
        g_dcd[i] = afsk_demod_dcd(&d) ? 1u : 0u;
    }
}

static void run_demod(float fs, size_t n, size_t reset_at)
{
    afsk_demod_cfg_t cfg = AFSK_DEMOD_CFG_1200(fs);
    run_demod_cfg(&cfg, n, reset_at);
}

/* Bit errors between tx data bits [LOCK_SKIP_BITS, 240 + ndata) and the demodulated
 * output at the best offset within the first ALIGN_SEARCH output bits. Missing
 * output bits count as errors. */
static size_t bit_errors(size_t ndata)
{
    size_t nref = 240u + ndata - LOCK_SKIP_BITS;
    size_t nout = g_nout < MAX_OUT_BITS ? g_nout : MAX_OUT_BITS;
    size_t best = nref;
    for (size_t o = 0; o < ALIGN_SEARCH; o++) {
        size_t e = 0;
        for (size_t k = 0; k < nref && e < best; k++) {
            size_t j = o + k;
            if (j >= nout || g_out[j] != (uint8_t)hdlc_bit_at(g_tx, LOCK_SKIP_BITS + k)) {
                e++;
            }
        }
        if (e < best) {
            best = e;
        }
    }
    return best;
}

/* Modulate 30 flags + ndata random bits + 2 flags per cfg, demodulate, return BER. */
static float run_ber(const sim_cfg_t *cfg, size_t ndata, const char *name)
{
    size_t nbits = make_tx(ndata, 4242u);
    size_t n = sim_build_bits(cfg, g_tx, nbits, g_sig, MAXS);
    CHECK(n < MAXS);
    run_demod(cfg->fs, n, cfg->lead_samples);
    size_t e = bit_errors(ndata);
    float ber = (float)e / (float)(240u + ndata - LOCK_SKIP_BITS);
    printf("  %-28s errors %zu / %zu  BER %.2e\n", name, e,
           (size_t)(240u + ndata - LOCK_SKIP_BITS), (double)ber);
    return ber;
}

static sim_cfg_t bits_cfg(float fs)
{
    sim_cfg_t c = SIM_CFG_DEFAULT(fs);
    c.tail_samples = (size_t)(3.0f * fs / 1200.0f);
    return c;
}

static void test_clean_bits_48k(void)
{
    sim_cfg_t c = bits_cfg(48000.0f);
    CHECK(run_ber(&c, 4000, "clean 48k") == 0.0f);
}

static void test_clean_bits_44k1(void)
{
    sim_cfg_t c = bits_cfg(44100.0f);
    CHECK(run_ber(&c, 4000, "clean 44.1k") == 0.0f);
}

static void test_noise_ber(void)
{
    sim_cfg_t c = bits_cfg(48000.0f);
    c.noise_sigma = 0.25f * c.amplitude;
    c.seed = 11u;
    CHECK(run_ber(&c, 4000, "noise sigma 0.25A") < 1e-3f);
}

static void test_twist(void)
{
    sim_cfg_t c = bits_cfg(48000.0f);
    c.noise_sigma = 0.1f * c.amplitude;
    c.seed = 12u;
    c.space_gain = 0.5f;
    CHECK(run_ber(&c, 4000, "twist space -6 dB") < 1e-3f);
    c.space_gain = 2.0f;
    CHECK(run_ber(&c, 4000, "twist space +6 dB") < 1e-3f);
}

static void test_baud_offset(void)
{
    sim_cfg_t c = bits_cfg(48000.0f);
    c.baud_scale = 0.99f;
    CHECK(run_ber(&c, 4000, "baud -1%") < 1e-3f);
    c.baud_scale = 1.01f;
    CHECK(run_ber(&c, 4000, "baud +1%") < 1e-3f);
}

static void test_dcd_noise_off(void)
{
    sim_cfg_t c = SIM_CFG_DEFAULT(48000.0f);
    c.noise_sigma = 3000.0f;
    c.seed = 13u;
    c.lead_samples = 5u * 48000u;
    size_t n = sim_build_bits(&c, g_tx, 0, g_sig, MAXS);
    CHECK_EQ_INT(n, 5u * 48000u);
    run_demod(48000.0f, n, 0);
    size_t on = 0;
    for (size_t i = 0; i < n; i++) {
        on += g_dcd[i];
    }
    printf("  %-28s DCD-on samples %zu / %zu\n", "noise only 5 s", on, n);
    CHECK_EQ_INT(on, 0);
}

/* One DCD on/off run at noise sigma 3000 with noise seed `seed`: no DCD in the 0.9 s of
 * noise before the signal, no drop once on, off within 0.1 s after the signal ends.
 * Returns the lock time in flags (8 bits) from the start of the preamble. */
static float dcd_on_off_run(uint32_t seed)
{
    const float fs = 48000.0f;
    sim_cfg_t c = SIM_CFG_DEFAULT(fs);
    c.noise_sigma = 3000.0f;
    c.seed = seed;
    c.lead_samples = 48000u;
    c.tail_samples = 48000u;
    size_t nbits = make_tx(2000, 777u);
    size_t n = sim_build_bits(&c, g_tx, nbits, g_sig, MAXS);
    CHECK(n < MAXS);
    run_demod(fs, n, 0);
    size_t sig_start = c.lead_samples, sig_end = n - c.tail_samples;

    size_t early_on = 0;
    for (size_t i = 0; i < (size_t)(0.9f * fs); i++) {
        early_on += g_dcd[i];
    }
    CHECK_EQ_INT(early_on, 0);

    size_t t_on = n;
    for (size_t i = sig_start; i < sig_end; i++) {
        if (g_dcd[i]) {
            t_on = i;
            break;
        }
    }
    CHECK(t_on < sig_end);

    /* once on, DCD holds for the rest of the signal */
    size_t drops = 0;
    for (size_t i = t_on; i < sig_end; i++) {
        drops += g_dcd[i] ? 0u : 1u;
    }
    CHECK_EQ_INT(drops, 0);

    size_t t_off = n;
    for (size_t i = sig_end; i < n; i++) {
        if (!g_dcd[i]) {
            t_off = i;
            break;
        }
    }
    size_t late_on = 0;
    for (size_t i = sig_end + (size_t)(0.1f * fs); i < n; i++) {
        late_on += g_dcd[i];
    }
    CHECK_EQ_INT(late_on, 0);

    float flags = (float)(t_on - sig_start) / (8.0f * fs / 1200.0f);
    printf("  DCD on/off seed %-2u           on after %.1f flags, off %.1f ms after end\n",
           (unsigned)seed, (double)flags, (double)((float)(t_off - sig_end) * 1000.0f / fs));
    return flags;
}

/* DCD lock at sigma 3000 (30-flag preamble) over a fixed set of noise seeds.
 * The bounds are regression bounds, not requirements: with the 900 Hz input high-pass
 * these 16 seeds measured mean 9.3, max 25.9 flags (2026-12-01; the wider sweep, 40
 * seeds with a 40-flag preamble, gave mean 8.0, max 33, see afsk_demod.c). A slower
 * lock than the bounds means the demodulator or DCD regressed. */
#define DCD_LOCK_SEED0 14u
#define DCD_LOCK_NSEEDS 16u
#define DCD_LOCK_MAX_FLAGS 28.0f  /* measured max 25.9 + margin, < 30-flag preamble */
#define DCD_LOCK_MEAN_FLAGS 12.0f /* measured mean 9.3 + margin */
static void test_dcd_on_off(void)
{
    float sum = 0.0f, max = 0.0f;
    for (uint32_t s = DCD_LOCK_SEED0; s < DCD_LOCK_SEED0 + DCD_LOCK_NSEEDS; s++) {
        float f = dcd_on_off_run(s);
        sum += f;
        if (f > max) {
            max = f;
        }
    }
    printf("  %-28s mean %.1f max %.1f flags (bound %.1f)\n", "DCD lock, all seeds",
           (double)(sum / (float)DCD_LOCK_NSEEDS), (double)max, (double)DCD_LOCK_MAX_FLAGS);
    CHECK(max <= DCD_LOCK_MAX_FLAGS);
    CHECK(sum / (float)DCD_LOCK_NSEEDS <= DCD_LOCK_MEAN_FLAGS);
}

static void test_silence_then_signal(void)
{
    const float fs = 48000.0f;
    sim_cfg_t c = bits_cfg(fs);
    c.lead_samples = 3u * 48000u;
    size_t nbits = make_tx(2000, 4242u);
    size_t n = sim_build_bits(&c, g_tx, nbits, g_sig, MAXS);
    CHECK(n < MAXS);
    run_demod(fs, n, c.lead_samples);
    size_t on = 0;
    for (size_t i = 0; i < c.lead_samples; i++) {
        on += g_dcd[i];
    }
    CHECK_EQ_INT(on, 0);
    size_t e = bit_errors(2000);
    printf("  %-28s errors %zu\n", "3 s silence then signal", e);
    CHECK_EQ_INT(e, 0);
}

/* sim_build: frames come out as their HDLC bit streams, in order, with gaps. */
static void test_sim_build_frames(void)
{
    const float fs = 48000.0f;
    static uint8_t f0[40], f1[100];
    sim_random_frame(f0, sizeof f0);
    sim_random_frame(f1, sizeof f1);
    CHECK(f0[14] == 0x03u && f0[15] == 0xF0u);
    CHECK((f0[13] & 1u) == 1u && (f0[6] & 1u) == 0u);
    CHECK(memcmp(f0 + 16, f1 + 16, 24) != 0);

    const uint8_t *frames[2] = {f0, f1};
    size_t lens[2] = {sizeof f0, sizeof f1};
    sim_cfg_t c = SIM_CFG_DEFAULT(fs);
    c.lead_samples = 1000;
    c.gap_samples = 2000;
    c.tail_samples = 500;
    size_t n = sim_build(&c, frames, lens, 2, g_sig, MAXS);
    size_t b0 = hdlc_tx_encode(f0, sizeof f0, 30, 2, g_tx, MAX_TX_BITS);
    size_t b1 = hdlc_tx_encode(f1, sizeof f1, 30, 2, g_tx, MAX_TX_BITS);
    size_t expect = 1000u + 2000u + 500u + (b0 + b1) * 40u;
    CHECK_EQ_INT(n, expect);
    for (size_t i = 0; i < 1000; i++) {
        CHECK(g_sig[i] == 0);
    }
    /* the second frame's encoded stream (last encoded into g_tx) is demodulated intact */
    run_demod(fs, n, 1000u + b0 * 40u + 2000u);
    size_t e = bit_errors(b1 - 240u);
    CHECK_EQ_INT(e, 0);
}

/* Packed (LSB-first) output bits of the 1200 demod on a noisy signal: count and CRC-16
 * (crc16_fcs) pinned to the values the pre-config code produced (seed/signal below). */
static void ref_stream(size_t *nbits, uint16_t *crc)
{
    sim_cfg_t c = bits_cfg(48000.0f);
    c.noise_sigma = 0.4f * c.amplitude;
    c.seed = 21u;
    size_t nb = make_tx(4000, 4242u);
    size_t n = sim_build_bits(&c, g_tx, nb, g_sig, MAXS);
    run_demod(c.fs, n, 0);
    static uint8_t packed[MAX_OUT_BITS / 8u + 1u];
    memset(packed, 0, sizeof packed);
    for (size_t i = 0; i < g_nout && i < MAX_OUT_BITS; i++) {
        set_bit(packed, i, g_out[i]);
    }
    *nbits = g_nout;
    *crc = crc16_fcs(packed, (g_nout + 7u) / 8u);
}

#define REF_1200_NBITS 4258u
#define REF_1200_CRC 0xE62Fu

static void test_cfg_1200_identical(void)
{
    size_t nb;
    uint16_t crc;
    ref_stream(&nb, &crc);
    printf("  ref stream: nbits %zu crc 0x%04X\n", nb, (unsigned)crc);
    CHECK_EQ_INT(nb, REF_1200_NBITS);
    CHECK_EQ_INT(crc, REF_1200_CRC);
}

static void test_cfg_300_clean_12k(void)
{
    const float fs = 12000.0f;
    sim_cfg_t c = SIM_CFG_300(fs);
    c.tail_samples = (size_t)(3.0f * fs / 300.0f);
    size_t nbits = make_tx(2000, 4242u);
    size_t n = sim_build_bits(&c, g_tx, nbits, g_sig, MAXS);
    CHECK(n < MAXS);
    afsk_demod_cfg_t dc = {fs, 300.0f, 1600.0f, 1800.0f, 30.0f, 1.0f, true, 1u, { 1.0f }};
    run_demod_cfg(&dc, n, 0);
    size_t e = bit_errors(2000);
    printf("  %-28s errors %zu / %zu\n", "300 baud clean 12k", e,
           (size_t)(240u + 2000u - LOCK_SKIP_BITS));
    CHECK_EQ_INT(e, 0);
}

/* ---- 300 baud (HF packet, demodulated at fs = input / 4) ---- */

#define BER300_NDATA 2000u
#define BER300_NREF (240u + BER300_NDATA - LOCK_SKIP_BITS)

static sim_cfg_t bits_cfg_300(float fs)
{
    sim_cfg_t c = SIM_CFG_300(fs);
    c.tail_samples = (size_t)(3.0f * fs / 300.0f);
    return c;
}

/* Modulate 30 flags + 2000 random bits + 2 flags per signal cfg, demodulate with dc. */
static float run_ber_300(const sim_cfg_t *c, const afsk_demod_cfg_t *dc, const char *name)
{
    size_t nbits = make_tx(BER300_NDATA, 4242u);
    size_t n = sim_build_bits(c, g_tx, nbits, g_sig, MAXS);
    CHECK(n < MAXS);
    run_demod_cfg(dc, n, c->lead_samples);
    size_t e = bit_errors(BER300_NDATA);
    float ber = (float)e / (float)BER300_NREF;
    printf("  %-28s errors %zu / %u  BER %.2e\n", name, e, BER300_NREF, (double)ber);
    return ber;
}

static void test_300_cfg(void)
{
    afsk_demod_cfg_t dc = afsk_demod_cfg_300(12000.0f, 25.0f);
    CHECK(dc.fs == 12000.0f);
    CHECK(dc.baud == 300.0f);
    CHECK(dc.mark_hz == 1625.0f);
    CHECK(dc.space_hz == 1825.0f);
}

static void test_300_offsets_clean(void)
{
    /* One demod at offset 0. modem_rx runs three demods 35 Hz apart, so a single demod sees
     * at most +-17.5 Hz: strict up to +-25 Hz. +-50 Hz is beyond what any demod sees in
     * modem_rx (that requirement is test_300_offsets_all_once in test_autobaud); here it is
     * only a regression bound, about 1.5x the BER measured with the valley-subtracted
     * decision of afsk_demod_cfg_300: -50 Hz 3.33e-2 (72 / 2160 bits), +50 Hz
     * 3.24e-3 (7 / 2160). */
    static const float offs[] = {-50.0f, -25.0f, -17.5f, 0.0f, 17.5f, 25.0f, 50.0f};
    afsk_demod_cfg_t dc = afsk_demod_cfg_300(12000.0f, 0.0f);
    for (unsigned i = 0; i < sizeof offs / sizeof offs[0]; i++) {
        sim_cfg_t c = bits_cfg_300(12000.0f);
        c.freq_offset_hz = offs[i];
        char name[40];
        snprintf(name, sizeof name, "300 clean offset %+.1f Hz", (double)offs[i]);
        float ber = run_ber_300(&c, &dc, name);
        if (fabsf(offs[i]) <= 25.0f) {
            CHECK(ber < 1e-3f);
        } else if (offs[i] < 0.0f) {
            CHECK(ber < 5e-2f);
        } else {
            CHECK(ber < 5e-3f);
        }
    }
}

static void test_300_clean_11k025(void)
{
    afsk_demod_cfg_t dc = afsk_demod_cfg_300(11025.0f, 0.0f);
    sim_cfg_t c = bits_cfg_300(11025.0f);
    CHECK(run_ber_300(&c, &dc, "300 clean 11.025k") == 0.0f);
}

static void test_300_noise(void)
{
    afsk_demod_cfg_t dc = afsk_demod_cfg_300(12000.0f, 0.0f);
    sim_cfg_t c = bits_cfg_300(12000.0f);
    c.noise_sigma = 0.25f * c.amplitude;
    c.seed = 31u;
    CHECK(run_ber_300(&c, &dc, "300 noise sigma 0.25A") < 1e-3f);
}

static void test_300_twist_offset(void)
{
    afsk_demod_cfg_t dc = afsk_demod_cfg_300(12000.0f, 50.0f);
    sim_cfg_t c = bits_cfg_300(12000.0f);
    c.freq_offset_hz = 50.0f;
    c.amplitude = 12000.0f;
    c.noise_sigma = 0.1f * c.amplitude;
    c.seed = 32u;
    c.space_gain = 0.5f;
    CHECK(run_ber_300(&c, &dc, "300 +50 Hz twist -6 dB") < 1e-3f);
    c.space_gain = 2.0f;
    CHECK(run_ber_300(&c, &dc, "300 +50 Hz twist +6 dB") < 1e-3f);
}

/* 5 s of noise: DCD never on. Then, for several noise seeds, a 30-flag preamble at
 * sigma 3000 must turn DCD on before the first data bit. */
static void test_300_dcd(void)
{
    const float fs = 12000.0f;
    afsk_demod_cfg_t dc = afsk_demod_cfg_300(fs, 0.0f);
    sim_cfg_t c = SIM_CFG_300(fs);
    c.noise_sigma = 3000.0f;
    c.seed = 33u;
    c.lead_samples = 5u * 12000u;
    size_t n = sim_build_bits(&c, g_tx, 0, g_sig, MAXS);
    CHECK_EQ_INT(n, 5u * 12000u);
    run_demod_cfg(&dc, n, 0);
    size_t on = 0;
    for (size_t i = 0; i < n; i++) {
        on += g_dcd[i];
    }
    printf("  %-28s DCD-on samples %zu / %zu\n", "300 noise only 5 s", on, n);
    CHECK_EQ_INT(on, 0);

    const size_t spb = 40u; /* samples per bit at 12 kHz */
    float sum = 0.0f, max = 0.0f;
    for (uint32_t seed = 34u; seed < 42u; seed++) {
        c.seed = seed;
        c.lead_samples = 6000u;
        c.tail_samples = 6000u;
        size_t nbits = make_tx(400, 777u);
        n = sim_build_bits(&c, g_tx, nbits, g_sig, MAXS);
        CHECK(n < MAXS);
        run_demod_cfg(&dc, n, 0);
        size_t t_on = n;
        for (size_t i = c.lead_samples; i < n; i++) {
            if (g_dcd[i]) {
                t_on = i;
                break;
            }
        }
        float flags = (float)(t_on - c.lead_samples) / (8.0f * (float)spb);
        sum += flags;
        if (flags > max) {
            max = flags;
        }
        CHECK(t_on < c.lead_samples + 240u * spb);
    }
    printf("  %-28s mean %.1f max %.1f flags (limit 30)\n", "300 DCD lock sigma 3000",
           (double)(sum / 8.0f), (double)max);
}

/* Per-slicer outputs for the several-slicer tests. */
#define NSL 3
static uint8_t g_sl_out[NSL][MAX_OUT_BITS];
static size_t g_sl_n[NSL];
static int g_sl_id[NSL] = { 0, 1, 2 };

static void on_bit_sl(void *ctx, int bit)
{
    int k = *(const int *)ctx;
    if (g_sl_n[k] < MAX_OUT_BITS) {
        g_sl_out[k][g_sl_n[k]] = (uint8_t)bit;
    }
    g_sl_n[k]++;
}

/* Each slicer calls back with its own ctx, and on a clean signal all of them decode it. */
static void test_slicer_ctx(void)
{
    static afsk_demod_t d;
    sim_cfg_t c = bits_cfg(48000.0f);
    size_t nbits = make_tx(2000, 4242u);
    size_t n = sim_build_bits(&c, g_tx, nbits, g_sig, MAXS);
    afsk_demod_cfg_t cfg = AFSK_DEMOD_CFG_1200(48000.0f);
    cfg.nslicers = 3;
    cfg.slicer_gain[0] = 1.0f;
    cfg.slicer_gain[1] = 0.7f;
    cfg.slicer_gain[2] = 1.4f;
    afsk_demod_init(&d, &cfg, on_bit_sl, &g_sl_id[0]);
    afsk_demod_set_slicer_ctx(&d, 1, &g_sl_id[1]);
    afsk_demod_set_slicer_ctx(&d, 2, &g_sl_id[2]);
    memset(g_sl_n, 0, sizeof g_sl_n);
    for (size_t i = 0; i < n; i++) {
        if (i == c.lead_samples) {
            memset(g_sl_n, 0, sizeof g_sl_n);
        }
        afsk_demod_sample(&d, g_sig[i]);
    }
    for (int k = 0; k < NSL; k++) {
        CHECK(g_sl_n[k] > 2000u);
        g_nout = g_sl_n[k];
        memcpy(g_out, g_sl_out[k], sizeof g_out);
        CHECK_EQ_INT(bit_errors(2000), 0);
    }
}

/* Reset keeps what init computed from the config (high-pass pole, NCO steps, tone scales,
 * slicer steps, gains, callbacks) and clears the rest: byte for byte a fresh init. */
static void reset_matches_init_one(const afsk_demod_cfg_t *cfg, uint32_t seed)
{
    static afsk_demod_t a, b;
    afsk_demod_init(&a, cfg, on_bit_sl, &g_sl_id[0]);
    for (unsigned k = 1; k < cfg->nslicers; k++) {
        afsk_demod_set_slicer_ctx(&a, k, &g_sl_id[k]);
    }
    for (int i = 0; i < 20000; i++) {
        seed = seed * 1103515245u + 12345u;
        afsk_demod_sample(&a, (int16_t)(seed >> 16));
    }
    afsk_demod_reset(&a);
    afsk_demod_init(&b, cfg, on_bit_sl, &g_sl_id[0]);
    for (unsigned k = 1; k < cfg->nslicers; k++) {
        afsk_demod_set_slicer_ctx(&b, k, &g_sl_id[k]);
    }
    CHECK(memcmp(&a, &b, sizeof a) == 0);
}

static void test_reset_matches_init(void)
{
    afsk_demod_cfg_t c1200 = AFSK_DEMOD_CFG_1200(48000.0f);
    c1200.hpf_corner_hz = 30.0f;
    c1200.nslicers = 3;
    c1200.slicer_gain[0] = 1.0f;
    c1200.slicer_gain[1] = 0.7f;
    c1200.slicer_gain[2] = 1.4f;
    reset_matches_init_one(&c1200, 11u);
    afsk_demod_cfg_t c300 = afsk_demod_cfg_300(12000.0f, 35.0f);
    reset_matches_init_one(&c300, 12u);
}

/* gain > 1 favours space: mark must exceed space by the gain on the shifted amplitudes. */
static void test_slicer_gain_decision(void)
{
    afsk_slicer_t s;
    afsk_slicer_init(&s, 48000.0f, 1200.0f, NULL, NULL);
    afsk_slicer_update(&s, 0.1f, 0.0f); /* shifted 0.6 vs 0.5 */
    CHECK_EQ_INT(s.prev_tone, 1);
    afsk_slicer_init(&s, 48000.0f, 1200.0f, NULL, NULL);
    afsk_slicer_set_gain(&s, 1.4f, -0.5f); /* 0.6 < 1.4 * 0.5 */
    afsk_slicer_update(&s, 0.1f, 0.0f);
    CHECK_EQ_INT(s.prev_tone, 0);
    afsk_slicer_set_gain(&s, 0.7f, -0.5f); /* 0.45 > 0.7 * 0.5 */
    afsk_slicer_update(&s, -0.05f, 0.0f);
    CHECK_EQ_INT(s.prev_tone, 1);
}

/* The demod's DCD is on while any slicer's is. */
static void test_dcd_any_slicer(void)
{
    static afsk_demod_t d;
    sim_cfg_t c = bits_cfg(48000.0f);
    size_t nbits = make_tx(1000, 99u);
    size_t n = sim_build_bits(&c, g_tx, nbits, g_sig, MAXS);
    afsk_demod_cfg_t cfg = AFSK_DEMOD_CFG_1200(48000.0f);
    cfg.nslicers = 2;
    cfg.slicer_gain[0] = 1.0f;
    cfg.slicer_gain[1] = 1.4f;
    afsk_demod_init(&d, &cfg, NULL, NULL);
    size_t on = 0, mismatch = 0;
    for (size_t i = 0; i < n; i++) {
        afsk_demod_sample(&d, g_sig[i]);
        bool any = afsk_demod_slicer_dcd(&d, 0) || afsk_demod_slicer_dcd(&d, 1);
        mismatch += afsk_demod_dcd(&d) != any;
        on += any;
    }
    CHECK(on > 0u);
    CHECK_EQ_INT(mismatch, 0);
    CHECK(!afsk_demod_slicer_dcd(&d, 5)); /* out of range */
}

/* afsk_demod_tone_levels: a pure tone of amplitude A reads about A on its own tone. */
static void tone_mean(float hz, float *mark, float *space)
{
    afsk_demod_t d;
    afsk_demod_cfg_t cfg = AFSK_DEMOD_CFG_1200(48000.0f);
    afsk_demod_init(&d, &cfg, NULL, NULL);
    double sm = 0.0, ss = 0.0;
    unsigned n = 0;
    for (unsigned i = 0; i < 48000u; i++) {
        float x = 10000.0f * sinf(2.0f * (float)M_PI * hz * (float)i / 48000.0f);
        afsk_demod_sample(&d, (int16_t)lrintf(x));
        if (i >= 4800u) {
            float m, s;
            afsk_demod_tone_levels(&d, &m, &s);
            sm += m;
            ss += s;
            n++;
        }
    }
    *mark = (float)(sm / n);
    *space = (float)(ss / n);
}

static void test_tone_levels(void)
{
    float m, s;
    tone_mean(1200.0f, &m, &s);
    printf("  1200 Hz: mark %.0f space %.0f\n", (double)m, (double)s);
    CHECK(fabsf(m - 10000.0f) < 300.0f);
    CHECK(s < 3000.0f);
    tone_mean(2200.0f, &m, &s);
    printf("  2200 Hz: mark %.0f space %.0f\n", (double)m, (double)s);
    CHECK(fabsf(s - 10000.0f) < 300.0f);
    CHECK(m < 3000.0f);
}

int main(void)
{
    test_tone_levels();
    test_clean_bits_48k();
    test_clean_bits_44k1();
    test_noise_ber();
    test_twist();
    test_baud_offset();
    test_dcd_noise_off();
    test_dcd_on_off();
    test_silence_then_signal();
    test_sim_build_frames();
    test_cfg_1200_identical();
    test_cfg_300_clean_12k();
    test_300_cfg();
    test_300_offsets_clean();
    test_300_clean_11k025();
    test_300_noise();
    test_300_twist_offset();
    test_300_dcd();
    test_slicer_ctx();
    test_slicer_gain_decision();
    test_dcd_any_slicer();
    test_reset_matches_init();
    printf("sizeof(afsk_demod_t) = %zu\n", sizeof(afsk_demod_t));
    return test_summary("test_afsk_demod");
}
