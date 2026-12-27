/* PC tests for the 300-baud single-speed receive chain (app/modem/modem_rx): ±50 Hz frequency
 * offset coverage, duplicate suppression across the shifted demodulators, speed isolation, and
 * 300-baud HPF meter hook. */
#include "hdlc.h"
#include "modem_rx.h"
#include "sim.h"
#include "test_util.h"

#include <string.h>

#define MAXS 6000000u
#define NFRAMES 20u
#define MAX_REC 64u
#define MAX_EV 256u

typedef struct {
    modem_speed_t speed;
    size_t len;
    bool ok;
    size_t t; /* sample index of the callback (exact only with blocks of 1) */
    uint8_t d[HDLC_MAX_FRAME];
} rec_t;

typedef struct {
    bool is_dcd; /* true: DCD event; false: frame callback */
    bool on;
    size_t t;
} ev_t;

static int16_t g_sig[MAXS];
static uint8_t g_frames[NFRAMES][HDLC_MAX_FRAME];
static const uint8_t *g_fp[NFRAMES];
static size_t g_lens[NFRAMES];
static modem_speed_t g_speeds[NFRAMES]; /* expected speed of each frame */

static rec_t g_rec[MAX_REC];
static size_t g_nrec;
static ev_t g_ev[MAX_EV];
static size_t g_nev;
static size_t g_pos;
static size_t g_dcd_on;

static void ev_add(bool is_dcd, bool on)
{
    if (g_nev < MAX_EV) {
        g_ev[g_nev].is_dcd = is_dcd;
        g_ev[g_nev].on = on;
        g_ev[g_nev].t = g_pos;
    }
    g_nev++;
}

static void on_frame(void *ctx, modem_speed_t speed, const uint8_t *f, size_t len, bool ok)
{
    (void)ctx;
    if (g_nrec < MAX_REC) {
        g_rec[g_nrec].speed = speed;
        g_rec[g_nrec].len = len;
        g_rec[g_nrec].ok = ok;
        g_rec[g_nrec].t = g_pos;
        memcpy(g_rec[g_nrec].d, f, len);
    }
    g_nrec++;
    ev_add(false, ok);
}

static void on_dcd(void *ctx, bool on)
{
    (void)ctx;
    if (on) {
        g_dcd_on++;
    }
    ev_add(true, on);
}

static modem_rx_t g_rx;
static bool g_no_hold; /* test_300_bad_frames: switch the bad-frame hold off */
static size_t g_speed_dcd[2]; /* blocks after which modem_rx_speed_dcd(speed) was on */

static size_t g_mask_nonzero, g_mask_wrong; /* pending_mask vs pending_len, see run_blocks */

static uint8_t expect_mask(const modem_rx_t *rx)
{
    uint8_t m = 0;
    for (int k = 0; k < (int)rx->nchan; k++) {
        if (rx->ch[k].pending_len != 0) {
            m |= (uint8_t)(1u << k);
        }
    }
    return m;
}

static void run_blocks_speed(float fs, modem_speed_t speed, size_t n, size_t block)
{
    g_mask_nonzero = g_mask_wrong = 0;
    modem_rx_cb_t cb = { on_frame, on_dcd, NULL };
    modem_rx_init(&g_rx, fs, speed, &cb);
    if (g_no_hold) {
        for (int k = 0; k < (int)g_rx.nchan; k++) {
            g_rx.ch[k].hold_bad = false;
        }
    }
    g_nrec = g_nev = g_dcd_on = 0;
    g_speed_dcd[0] = g_speed_dcd[1] = 0;
    for (size_t i = 0; i < n; i += block) {
        size_t k = (n - i < block) ? n - i : block;
        g_pos = i;
        modem_rx_process(&g_rx, g_sig + i, k);
        g_mask_wrong += g_rx.pending_mask != expect_mask(&g_rx);
        g_mask_nonzero += g_rx.pending_mask != 0;
        g_speed_dcd[MODEM_SPEED_1200] += modem_rx_speed_dcd(&g_rx, MODEM_SPEED_1200);
        g_speed_dcd[MODEM_SPEED_300] += modem_rx_speed_dcd(&g_rx, MODEM_SPEED_300);
    }
}

static void run_blocks(float fs, size_t n, size_t block)
{
    run_blocks_speed(fs, MODEM_SPEED_300, n, block);
}

/* Random frames with lengths in [lo, hi], all expected at `speed`. */
static void make_frames(uint32_t seed, size_t lo, size_t hi, modem_speed_t speed)
{
    rng_seed(seed);
    for (size_t i = 0; i < NFRAMES; i++) {
        g_lens[i] = lo + rng_u32() % (hi - lo + 1u);
        sim_random_frame(g_frames[i], g_lens[i]);
        g_fp[i] = g_frames[i];
        g_speeds[i] = speed;
    }
}

typedef struct {
    size_t once;      /* expected frames reported exactly once, good, with the right speed */
    size_t dup;       /* extra good reports of an expected frame */
    size_t wrong;     /* good reports with the wrong speed or matching no expected frame */
    size_t bad;       /* bad-FCS reports */
    bool in_order;    /* good reports of expected frames came in expected order */
} score_t;

static score_t score(size_t nexp)
{
    score_t s = { 0, 0, 0, 0, true };
    size_t count[NFRAMES] = { 0 };
    size_t last = 0;
    bool any = false;
    size_t n = g_nrec < MAX_REC ? g_nrec : MAX_REC;
    for (size_t i = 0; i < n; i++) {
        if (!g_rec[i].ok) {
            s.bad++;
            continue;
        }
        size_t k = 0;
        while (k < nexp && !(g_rec[i].len == g_lens[k] &&
                             memcmp(g_rec[i].d, g_frames[k], g_lens[k]) == 0)) {
            k++;
        }
        if (k == nexp || g_rec[i].speed != g_speeds[k]) {
            s.wrong++;
            continue;
        }
        if (any && k < last) {
            s.in_order = false;
        }
        any = true;
        last = k;
        count[k]++;
    }
    for (size_t k = 0; k < nexp; k++) {
        s.once += count[k] >= 1u;
        s.dup += count[k] > 1u ? count[k] - 1u : 0u;
    }
    return s;
}

static void print_score(const char *name, score_t s)
{
    printf("%-30s once %2zu/%u dup %zu wrong %zu bad %zu%s\n", name, s.once, NFRAMES, s.dup,
           s.wrong, s.bad, s.in_order ? "" : " OUT OF ORDER");
}

static size_t count_speed(modem_speed_t speed)
{
    size_t c = 0;
    for (size_t i = 0; i < g_nrec && i < MAX_REC; i++) {
        c += g_rec[i].speed == speed;
    }
    return c;
}

static score_t run_300(float fs, float offset_hz, float sigma_rel, uint32_t seed)
{
    sim_cfg_t c = SIM_CFG_300(fs);
    c.freq_offset_hz = offset_hz;
    c.noise_sigma = sigma_rel * c.amplitude;
    c.seed = seed;
    size_t n = sim_build(&c, g_fp, g_lens, NFRAMES, g_sig, MAXS);
    CHECK(n < MAXS);
    run_blocks(fs, n, 48);
    return score(NFRAMES);
}

static void expect_all_once(const char *name, score_t s)
{
    print_score(name, s);
    CHECK_EQ_INT(s.once, NFRAMES);
    CHECK_EQ_INT(s.dup, 0);
    CHECK_EQ_INT(s.wrong, 0);
    CHECK_EQ_INT(s.bad, 0);
    CHECK(s.in_order);
}

static void test_300_offsets_all_once(void)
{
    static const float offs[] = { -50.0f, -25.0f, -17.0f, 0.0f, 17.0f, 25.0f, 50.0f };
    uint32_t dups = 0;
    make_frames(31, 20, 120, MODEM_SPEED_300);
    for (size_t i = 0; i < sizeof offs / sizeof offs[0]; i++) {
        char name[48];
        snprintf(name, sizeof name, "300 offset %+.0f Hz", (double)offs[i]);
        expect_all_once(name, run_300(48000.0f, offs[i], 0.1f, 100u + (uint32_t)i));
        modem_rx_stats_t st;
        modem_rx_get_stats(&g_rx, &st);
        dups += st.duplicates;
    }
    printf("300 offsets: duplicates suppressed %u\n", (unsigned)dups);
    if (MODEM_RX_300_N > 1) {
        CHECK(dups > 0); /* neighbouring shifted demods did decode the same frames */
    }
}

/* Noise sigma 0.3 A at 48 kHz (about 0.15 A in the 6 kHz band after the decimator). */
static void test_300_noise(void)
{
    static const float offs[] = { 0.0f, 50.0f, -50.0f };
    /* measured with MODEM_RX_300_N 3 (spacing 35 Hz): 20/20 at each offset */
    static const unsigned measured[] = { 20u, 20u, 20u };
    make_frames(32, 20, 120, MODEM_SPEED_300);
    for (size_t i = 0; i < sizeof offs / sizeof offs[0]; i++) {
        char name[48];
        snprintf(name, sizeof name, "300 noise 0.3A %+.0f Hz", (double)offs[i]);
        score_t s = run_300(48000.0f, offs[i], 0.3f, 200u + (uint32_t)i);
        print_score(name, s);
        CHECK(s.once * 100u + 10u * NFRAMES >= measured[i] * 100u);
        CHECK_EQ_INT(s.dup, 0);
        CHECK_EQ_INT(s.wrong, 0);
    }
}

/* Build NFRAMES frames alternating 1200 (even) and 300 (odd), each with its own
 * modulator run followed by 0.5 s of silence; light noise over each piece. */
static size_t build_mixed(float fs, float sigma_rel, uint32_t seed)
{
    rng_seed(seed);
    for (size_t i = 0; i < NFRAMES; i++) {
        bool slow = (i & 1u) != 0;
        size_t hi = slow ? 120u : 200u;
        g_lens[i] = 20u + rng_u32() % (hi - 20u + 1u);
        sim_random_frame(g_frames[i], g_lens[i]);
        g_fp[i] = g_frames[i];
        g_speeds[i] = slow ? MODEM_SPEED_300 : MODEM_SPEED_1200;
    }
    size_t pos = 0;
    for (size_t i = 0; i < NFRAMES; i++) {
        sim_cfg_t c = SIM_CFG_DEFAULT(fs);
        if (g_speeds[i] == MODEM_SPEED_300) {
            c = (sim_cfg_t)SIM_CFG_300(fs);
        }
        c.noise_sigma = sigma_rel * c.amplitude;
        c.tail_samples = (size_t)(0.5f * fs);
        c.seed = seed + 1u + (uint32_t)i;
        pos += sim_build(&c, &g_fp[i], &g_lens[i], 1, g_sig + pos, MAXS - pos);
    }
    CHECK(pos < MAXS);
    return pos;
}

/* Mixed stream decoded separately in 1200 and 300 single-speed modes: each mode picks up only
 * its own frames and ignores the other speed. */
static void test_mixed_stream(void)
{
    size_t n = build_mixed(48000.0f, 0.1f, 41);
    run_blocks_speed(48000.0f, MODEM_SPEED_1200, n, 48);
    CHECK_EQ_INT(g_nrec, NFRAMES / 2u);
    CHECK_EQ_INT(count_speed(MODEM_SPEED_300), 0);
    for (size_t i = 0; i < g_nrec; i++) {
        CHECK(g_rec[i].ok && g_rec[i].speed == MODEM_SPEED_1200);
    }
    run_blocks_speed(48000.0f, MODEM_SPEED_300, n, 48);
    CHECK_EQ_INT(g_nrec, NFRAMES / 2u);
    CHECK_EQ_INT(count_speed(MODEM_SPEED_1200), 0);
    for (size_t i = 0; i < g_nrec; i++) {
        CHECK(g_rec[i].ok && g_rec[i].speed == MODEM_SPEED_300);
    }
}

static void check_no_cross_dcd(void);

static void test_no_cross_detection(void)
{
    make_frames(51, 20, 200, MODEM_SPEED_1200);
    sim_cfg_t c = SIM_CFG_DEFAULT(48000.0f);
    size_t n = sim_build(&c, g_fp, g_lens, NFRAMES, g_sig, MAXS);
    /* 1200 signal into 300-only receiver -> 0 frames, 0 DCD. */
    run_blocks_speed(48000.0f, MODEM_SPEED_300, n, 48);
    printf("1200 into 300 mode: reports %zu\n", g_nrec);
    CHECK_EQ_INT(g_nrec, 0);
    /* 1200 signal into 1200-only receiver -> all frames. */
    run_blocks_speed(48000.0f, MODEM_SPEED_1200, n, 48);
    expect_all_once("1200 only", score(NFRAMES));

    make_frames(52, 20, 120, MODEM_SPEED_300);
    c = (sim_cfg_t)SIM_CFG_300(48000.0f);
    n = sim_build(&c, g_fp, g_lens, NFRAMES, g_sig, MAXS);
    /* 300 signal into 1200-only receiver -> 0 frames. */
    run_blocks_speed(48000.0f, MODEM_SPEED_1200, n, 48);
    printf("300 into 1200 mode: reports %zu\n", g_nrec);
    CHECK_EQ_INT(g_nrec, 0);
    /* 300 signal into 300-only receiver -> all frames. */
    run_blocks_speed(48000.0f, MODEM_SPEED_300, n, 48);
    expect_all_once("300 only", score(NFRAMES));

    check_no_cross_dcd();
}

static void check_no_cross_dcd(void)
{
    static const float sigmas[] = { 0.0f, 0.1f, 0.4f };
    for (size_t i = 0; i < sizeof sigmas / sizeof sigmas[0]; i++) {
        for (int slow = 0; slow < 2; slow++) {
            modem_speed_t own = slow ? MODEM_SPEED_300 : MODEM_SPEED_1200;
            modem_speed_t other = slow ? MODEM_SPEED_1200 : MODEM_SPEED_300;
            make_frames(53u + (uint32_t)i, 20, 120, own);
            sim_cfg_t c = SIM_CFG_DEFAULT(48000.0f);
            if (slow) {
                c = (sim_cfg_t)SIM_CFG_300(48000.0f);
            }
            c.noise_sigma = sigmas[i] * c.amplitude;
            c.gap_samples = 24000;
            c.seed = 54u + (uint32_t)i;
            size_t n = sim_build(&c, g_fp, g_lens, NFRAMES, g_sig, MAXS);
            CHECK(n < MAXS);
            run_blocks_speed(48000.0f, own, n, 1);
            CHECK(g_speed_dcd[own] > 0u);
            CHECK_EQ_INT(g_speed_dcd[other], 0);
            run_blocks_speed(48000.0f, other, n, 1);
            printf("%s into %s, sigma %.1fA: cross DCD %zu reports %zu\n",
                   slow ? "300" : "1200", slow ? "1200" : "300", (double)sigmas[i],
                   g_speed_dcd[other], g_nrec);
            CHECK_EQ_INT(g_speed_dcd[other], 0);
            CHECK_EQ_INT(g_nrec, 0);
        }
    }
}

static void test_noise_only(void)
{
    sim_cfg_t c = SIM_CFG_DEFAULT(48000.0f);
    c.noise_sigma = 3000.0f;
    c.lead_samples = 30u * 48000u;
    size_t n = sim_build(&c, g_fp, g_lens, 0, g_sig, MAXS);
    CHECK_EQ_INT(n, c.lead_samples);
    run_blocks(48000.0f, n, 48);
    modem_rx_stats_t st;
    modem_rx_get_stats(&g_rx, &st);
    printf("noise only 30 s: frames %zu dcd on %zu dropped %u\n", g_nrec, g_dcd_on,
           (unsigned)st.dropped);
    CHECK_EQ_INT(g_nrec, 0);
    CHECK_EQ_INT(g_dcd_on, 0);
}

static void test_long_300_frame(void)
{
    rng_seed(61);
    g_lens[0] = HDLC_MAX_FRAME - 2u; /* 338-byte frame + FCS = the HDLC maximum */
    sim_random_frame(g_frames[0], g_lens[0]);
    g_fp[0] = g_frames[0];
    g_speeds[0] = MODEM_SPEED_300;
    sim_cfg_t c = SIM_CFG_300(48000.0f);
    c.noise_sigma = 0.1f * c.amplitude;
    c.lead_samples = 24000;
    c.tail_samples = 48000;
    size_t n = sim_build(&c, g_fp, g_lens, 1, g_sig, MAXS);
    run_blocks(48000.0f, n, 1);
    score_t s = score(1);
    printf("long 300 frame: once %zu reports %zu dcd on %zu\n", s.once, g_nrec, g_dcd_on);
    CHECK_EQ_INT(s.once, 1);
    CHECK_EQ_INT(g_nrec, 1);
    /* DCD rises once inside the preamble (before the opening flag's last bit) and stays
     * on until the frame callback. */
    size_t preamble_end = c.lead_samples + (size_t)c.flags_before * 8u * 160u;
    bool dcd = false, seen = false;
    size_t on_t = 0, ons = 0;
    for (size_t i = 0; i < g_nev && i < MAX_EV; i++) {
        if (g_ev[i].is_dcd) {
            if (!seen) {
                dcd = g_ev[i].on;
                ons += g_ev[i].on;
                on_t = g_ev[i].t;
            }
        } else {
            seen = true;
            CHECK(dcd);
        }
    }
    CHECK(seen);
    CHECK_EQ_INT(ons, 1);
    CHECK(on_t < preamble_end);
}

static void test_fs_44k1(void)
{
    make_frames(71, 20, 120, MODEM_SPEED_300);
    expect_all_once("300 at 44.1 kHz", run_300(44100.0f, 0.0f, 0.1f, 7));
}

static void test_block_sizes(void)
{
    static rec_t ref[MAX_REC];
    static const size_t blocks[] = { 1, 7, 48, 4096 };
    make_frames(81, 20, 120, MODEM_SPEED_300);
    sim_cfg_t c = SIM_CFG_300(48000.0f);
    c.noise_sigma = 0.1f * c.amplitude;
    size_t n = sim_build(&c, g_fp, g_lens, NFRAMES, g_sig, MAXS);
    size_t nref = 0;
    for (size_t b = 0; b < sizeof blocks / sizeof blocks[0]; b++) {
        run_blocks(48000.0f, n, blocks[b]);
        if (b == 0) {
            nref = g_nrec < MAX_REC ? g_nrec : MAX_REC;
            memcpy(ref, g_rec, sizeof ref);
            CHECK_EQ_INT(nref, NFRAMES);
        }
        CHECK_EQ_INT(g_nrec, nref);
        for (size_t i = 0; i < nref && i < g_nrec; i++) {
            CHECK_EQ_INT(g_rec[i].speed, ref[i].speed);
            CHECK_EQ_INT(g_rec[i].ok, ref[i].ok);
            CHECK(g_rec[i].len == ref[i].len && memcmp(g_rec[i].d, ref[i].d, ref[i].len) == 0);
        }
    }
}

typedef struct {
    size_t count, skip, sum_n;
    uint64_t sum_abs;
} meter_acc_t;

static void on_meter_300(void *ctx, const int16_t *samples, size_t n)
{
    meter_acc_t *a = ctx;
    for (size_t i = 0; i < n; i++) {
        a->count++;
        if (a->count > a->skip) {
            int32_t v = samples[i];
            a->sum_abs += (uint32_t)(v < 0 ? -v : v);
            a->sum_n++;
        }
    }
}

static void test_300_meter_hook_rejects_50hz_hum(void)
{
    modem_rx_cb_t cb = { on_frame, on_dcd, NULL };
    modem_rx_init(&g_rx, 48000.0f, MODEM_SPEED_300, &cb);

    /* 50 Hz mains hum at 30 % FS (amp = 9830) -> heavily attenuated (< 2 % FS = 655). */
    for (size_t i = 0; i < 4800u; i++) {
        g_sig[i] = (int16_t)(9830.0 * sin(2.0 * 3.14159265358979323846 * 50.0 * (double)i / 48000.0));
    }
    meter_acc_t hum = { .skip = 120u };
    modem_rx_set_bpf_hook(&g_rx, on_meter_300, &hum);
    modem_rx_process(&g_rx, g_sig, 4800u);
    CHECK(hum.sum_n > 0u);
    uint32_t hum_rms = (uint32_t)((hum.sum_abs / hum.sum_n) * 5u / 4u);
    CHECK(hum_rms < 655u);

    /* 1700 Hz in-band tone at 15 % FS (amp = 4915) -> inside OK band (2621..7208). */
    modem_rx_reset(&g_rx);
    for (size_t i = 0; i < 4800u; i++) {
        g_sig[i] = (int16_t)(4915.0 * sin(2.0 * 3.14159265358979323846 * 1700.0 * (double)i / 48000.0));
    }
    meter_acc_t tone = { .skip = 120u };
    modem_rx_set_bpf_hook(&g_rx, on_meter_300, &tone);
    modem_rx_process(&g_rx, g_sig, 4800u);
    CHECK(tone.sum_n > 0u);
    uint32_t tone_rms = (uint32_t)((tone.sum_abs / tone.sum_n) * 5u / 4u);
    CHECK(tone_rms >= 2621u && tone_rms <= 7208u);
}

/* Best positional byte match of a received frame against the transmitted ones, as the
 * number of equal bytes over the shorter length (0 if no sent frame is within +-1 byte). */
static size_t best_match(const uint8_t *d, size_t len)
{
    size_t best = 0;
    for (size_t k = 0; k < NFRAMES; k++) {
        if (len + 1u < g_lens[k] || len > g_lens[k] + 1u) {
            continue;
        }
        size_t m = len < g_lens[k] ? len : g_lens[k], eq = 0;
        for (size_t i = 0; i < m; i++) {
            eq += d[i] == g_frames[k][i];
        }
        best = eq > best ? eq : best;
    }
    return best;
}

/* Good reports of length within +-1 byte of r that closed in [r->t - before, r->t + after]
 * (blocks of 1: rec.t is the exact sample of each callback). */
static size_t count_twins(const rec_t *r, size_t nr, size_t before, size_t after)
{
    size_t c = 0;
    for (size_t j = 0; j < nr; j++) {
        const rec_t *g = &g_rec[j];
        if (g->ok && g->len + 1u >= r->len && g->len <= r->len + 1u &&
            ((g->t <= r->t && r->t - g->t <= before) || (g->t > r->t && g->t - r->t <= after))) {
            c++;
        }
    }
    return c;
}

/* Held bad-frame path (modem_rx.c: good_twin, the hold cancelled by a later good twin,
 * flush_pending): 300-baud frames in heavy noise (48 kHz, gap 0.5 s), where some frames
 * fail the FCS on every demod. Bad reports come from ch->hdlc.buf one bit after the frame
 * closed, so their contents must still be the received frame (not a reused buffer).
 * Offset 0 is the plain case. At +17 Hz (between two demods) one demod often closes a
 * frame bad within a bit of a neighbour closing it good, which is what the hold is for
 * (at offset 0 no such pair occurred in 64 scratch runs at sigma 1.7-2.0 A); a third run
 * with the hold switched off proves that this signal has such pairs on both sides (good
 * before the bad close: good_twin; good after it: the hold is cancelled).
 * The seeds are fixed: a bad frame with a bit slip in the middle (a false stuffing bit)
 * is a genuine reception but fails the positional 90 % match, so not every seed passes
 * check (b) even with a correct implementation. Frame contents come from the process-wide
 * generator in sim.c, so the chosen seeds hold for this test order. */
static void check_300_bad_frames(float sigma_rel, float offset_hz, uint32_t seed,
                                 bool twins_exist)
{
    static rec_t ref[MAX_REC];
    make_frames(91, 20, 120, MODEM_SPEED_300);
    sim_cfg_t c = SIM_CFG_300(48000.0f);
    c.noise_sigma = sigma_rel * c.amplitude;
    c.freq_offset_hz = offset_hz;
    c.gap_samples = 24000;
    c.seed = seed;
    size_t n = sim_build(&c, g_fp, g_lens, NFRAMES, g_sig, MAXS);
    CHECK(n < MAXS);
    const size_t bit = 160; /* one 300-baud bit at 48 kHz, input samples */
    char name[48];
    snprintf(name, sizeof name, "300 bad %.1fA %+.0f Hz", (double)sigma_rel, (double)offset_hz);

    run_blocks(48000.0f, n, 1);
    size_t nr = g_nrec < MAX_REC ? g_nrec : MAX_REC;
    CHECK(g_nrec <= MAX_REC);
    score_t s = score(NFRAMES);
    size_t nbad = 0, intact = 0, twins = 0;
    for (size_t i = 0; i < nr; i++) {
        const rec_t *r = &g_rec[i];
        if (r->ok) {
            continue;
        }
        nbad++;
        CHECK_EQ_INT(r->speed, MODEM_SPEED_300);
        /* (b) contents: >= 90 % of the bytes equal to a sent frame of length +-1 */
        intact += best_match(r->d, r->len) * 10u >= r->len * 9u;
        /* (c) A held bad frame is reported at the first decimated sample >= 1 bit after
         * it closed (t_close in [t - 1 bit - 3, t - 1 bit]). Any good frame closing from
         * 1 bit before t_close up to the report cancels it. A good report fires when its
         * frame closes, so a good report in [t - 2 bits, t] is a twin that should have
         * suppressed this bad report. A good frame closing after the report is more than
         * a bit away and legitimately not a twin. A twin dropped as a duplicate is not
         * visible, but the copy that was reported closed earlier and is checked too. */
        twins += count_twins(r, nr, 2u * bit, 0);
    }
    modem_rx_stats_t st;
    modem_rx_get_stats(&g_rx, &st);
    print_score(name, s);
    printf("%s: bad reports %zu, intact %zu, unsuppressed twins %zu, dropped %u\n", name, nbad,
           intact, twins, (unsigned)st.dropped);
    CHECK(nbad >= 1u);          /* (a) */
    CHECK_EQ_INT(intact, nbad); /* (b) */
    CHECK_EQ_INT(twins, 0);     /* (c) */
    CHECK_EQ_INT(s.wrong, 0);
    CHECK_EQ_INT(s.dup, 0);
    CHECK_EQ_INT(g_mask_wrong, 0); /* pending_mask follows pending_len every sample */
    CHECK(g_mask_nonzero > 0u);
    memcpy(ref, g_rec, sizeof ref);

    /* (d) the same callbacks, in the same order, for blocks of 48 */
    run_blocks(48000.0f, n, 48);
    CHECK_EQ_INT(g_nrec, nr);
    for (size_t i = 0; i < nr && i < g_nrec; i++) {
        CHECK_EQ_INT(g_rec[i].speed, ref[i].speed);
        CHECK_EQ_INT(g_rec[i].ok, ref[i].ok);
        CHECK(g_rec[i].len == ref[i].len && memcmp(g_rec[i].d, ref[i].d, ref[i].len) == 0);
    }

    if (!twins_exist) {
        return;
    }
    /* Same signal with the hold off: bad frames are reported when they close, without the
     * twin check, so the good/bad pairs the hold suppressed become visible. */
    g_no_hold = true;
    run_blocks(48000.0f, n, 1);
    g_no_hold = false;
    CHECK_EQ_INT(g_mask_wrong, 0);
    CHECK_EQ_INT(g_mask_nonzero, 0);
    nr = g_nrec < MAX_REC ? g_nrec : MAX_REC;
    size_t before = 0, after = 0;
    for (size_t i = 0; i < nr; i++) {
        if (!g_rec[i].ok) {
            before += count_twins(&g_rec[i], nr, bit, 0);
            after += count_twins(&g_rec[i], nr, 0, bit);
        }
    }
    printf("%s, hold off: twins closing before %zu, after %zu\n", name, before, after);
    CHECK(before >= 1u);
    CHECK(after >= 1u);
}

static void test_300_bad_frames(void)
{
    check_300_bad_frames(1.9f, 0.0f, 92, false);
    check_300_bad_frames(1.7f, 17.0f, 92, true);
}

int main(void)
{
    test_300_offsets_all_once();
    test_300_noise();
    test_300_bad_frames();
    test_mixed_stream();
    test_no_cross_detection();
    test_noise_only();
    test_long_300_frame();
    test_fs_44k1();
    test_block_sizes();
    test_300_meter_hook_rejects_50hz_hum();
    return test_summary("test_autobaud");
}
