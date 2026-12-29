/* PC loopback tests for app/modem/modem_rx: sim signal -> demod -> HDLC -> sink. */
#include "afsk_mod.h"
#include "hdlc.h"
#include "modem_rx.h"
#include "sim.h"
#include "test_util.h"

#include <string.h>

#define MAXS 1600000u
#define NFRAMES 20u
#define MAX_REC 64u
#define MAX_EV 256u
#define MAX_LEN 200u

typedef struct {
    size_t len;
    bool ok;
    uint8_t d[HDLC_MAX_FRAME];
} rec_t;

typedef struct {
    bool is_dcd; /* true: DCD event (on = new state); false: frame callback */
    bool on;
    size_t t; /* sample index when it happened (valid when processing in blocks of 1) */
} ev_t;

static int16_t g_sig[MAXS];
static uint8_t g_frames[NFRAMES][MAX_LEN];
static const uint8_t *g_fp[NFRAMES];
static size_t g_lens[NFRAMES];

static rec_t g_rec[MAX_REC];
static size_t g_nrec;
static ev_t g_ev[MAX_EV];
static size_t g_nev;
static size_t g_pos; /* current sample index, maintained by run_block1 */
static size_t g_dcd_on, g_dcd_off;
static modem_rx_stats_t g_stats; /* of the last run_blocks */
static bool g_no_hold;           /* run_blocks: 1200 channels report bad frames at once */
static int8_t g_twist_pre[2];       /* run_blocks: modem_rx_set_twist calls after init */
static int g_ntwist;

static void sink_reset(void)
{
    g_nrec = 0;
    g_nev = 0;
    g_dcd_on = g_dcd_off = 0;
}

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
    CHECK_EQ_INT(speed, MODEM_SPEED_1200); /* these tests send 1200 baud only */
    if (g_nrec < MAX_REC) {
        g_rec[g_nrec].len = len;
        g_rec[g_nrec].ok = ok;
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
    } else {
        g_dcd_off++;
    }
    ev_add(true, on);
}

static void make_frames(uint32_t seed)
{
    rng_seed(seed);
    for (size_t i = 0; i < NFRAMES; i++) {
        g_lens[i] = 20u + rng_u32() % (MAX_LEN - 20u + 1u);
        sim_random_frame(g_frames[i], g_lens[i]);
        g_fp[i] = g_frames[i];
    }
}

/* Pending-mask check (run_blocks): bit k of pending_mask must equal ch[k].pending_len != 0
 * after every modem_rx_process call. */
static size_t g_mask_nonzero, g_mask_wrong;
static modem_rx_t *g_rxp; /* receiver of the last run_blocks */

static uint8_t expect_mask(const modem_rx_t *rx)
{
    uint8_t m = 0;
    for (int k = 0; k < rx->nchan; k++) {
        if (rx->ch[k].pending_len != 0) {
            m |= (uint8_t)(1u << k);
        }
    }
    return m;
}

/* Process n samples in blocks of `block`, with a fresh modem_rx. Returns dropped. */
static uint32_t run_blocks(float fs, size_t n, size_t block)
{
    static modem_rx_t rx;
    g_rxp = &rx;
    g_mask_nonzero = g_mask_wrong = 0;
    modem_rx_cb_t cb = { on_frame, on_dcd, NULL };
    modem_rx_init(&rx, fs, MODEM_SPEED_1200, &cb);
    for (int k = 0; g_no_hold && k < MODEM_RX_1200_N; k++) {
        rx.ch[k].hold_bad = false;
    }
    for (int i = 0; i < g_ntwist; i++) {
        modem_rx_set_twist(&rx, g_twist_pre[i]);
    }
    sink_reset();
    for (size_t i = 0; i < n; i += block) {
        g_pos = i;
        modem_rx_process(&rx, g_sig + i, (n - i < block) ? n - i : block);
        g_mask_wrong += rx.pending_mask != expect_mask(&rx);
        g_mask_nonzero += rx.pending_mask != 0;
    }
    modem_rx_stats_t st;
    modem_rx_get_stats(&rx, &st);
    g_stats = st;
    return st.dropped;
}

typedef struct {
    size_t matched; /* good frames equal to an expected frame, in order */
    size_t good, bad;
} score_t;

static score_t score(size_t nexp)
{
    score_t s = { 0, 0, 0 };
    size_t cur = 0;
    size_t n = g_nrec < MAX_REC ? g_nrec : MAX_REC;
    for (size_t i = 0; i < n; i++) {
        if (!g_rec[i].ok) {
            s.bad++;
            continue;
        }
        s.good++;
        for (size_t k = cur; k < nexp; k++) {
            if (g_rec[i].len == g_lens[k] && memcmp(g_rec[i].d, g_frames[k], g_lens[k]) == 0) {
                s.matched++;
                cur = k + 1;
                break;
            }
        }
    }
    return s;
}

static size_t build(const sim_cfg_t *cfg)
{
    return sim_build(cfg, g_fp, g_lens, NFRAMES, g_sig, MAXS);
}

static score_t run_cfg(const sim_cfg_t *cfg)
{
    size_t n = build(cfg);
    CHECK(n < MAXS);
    run_blocks(cfg->fs, n, 48);
    return score(NFRAMES);
}

static void expect_all(const char *name, const sim_cfg_t *cfg)
{
    score_t s = run_cfg(cfg);
    printf("%s: matched %zu/%u good %zu bad %zu\n", name, s.matched, NFRAMES, s.good, s.bad);
    CHECK_EQ_INT(s.matched, NFRAMES);
    CHECK_EQ_INT(s.good, NFRAMES);
    CHECK_EQ_INT(s.bad, 0);
}

static void test_clean_all_frames(void)
{
    make_frames(11);
    sim_cfg_t c = SIM_CFG_DEFAULT(48000.0f);
    expect_all("clean 48k", &c);
}

static void test_clean_44k1(void)
{
    make_frames(12);
    sim_cfg_t c = SIM_CFG_DEFAULT(44100.0f);
    expect_all("clean 44.1k", &c);
}

static void test_noise_levels(void)
{
    make_frames(13);
    sim_cfg_t c = SIM_CFG_DEFAULT(48000.0f);
    c.noise_sigma = 0.25f * c.amplitude;
    expect_all("noise 0.25A", &c);

    c.noise_sigma = 0.5f * c.amplitude;
    score_t s = run_cfg(&c);
    printf("noise 0.5A: matched %zu/%u good %zu bad %zu\n", s.matched, NFRAMES, s.good, s.bad);
    /* measured 20/20 (100 %); asserted with a 10 percentage point margin */
    CHECK(s.matched * 100u >= 90u * NFRAMES);
}

static void test_twist_pm6db(void)
{
    make_frames(14);
    sim_cfg_t c = SIM_CFG_DEFAULT(48000.0f);
    c.noise_sigma = 0.1f * c.amplitude;
    c.space_gain = 2.0f;
    expect_all("twist +6 dB", &c);
    c.space_gain = 0.5f;
    expect_all("twist -6 dB", &c);
}

static void test_baud_offset_pm1pct(void)
{
    make_frames(15);
    sim_cfg_t c = SIM_CFG_DEFAULT(48000.0f);
    c.noise_sigma = 0.1f * c.amplitude;
    c.baud_scale = 1.01f;
    expect_all("baud +1%", &c);
    c.baud_scale = 0.99f;
    expect_all("baud -1%", &c);
}

static void test_short_preamble(void)
{
    make_frames(16);
    sim_cfg_t c = SIM_CFG_DEFAULT(48000.0f);
    c.flags_before = 8;
    expect_all("short preamble", &c);
}

static void test_block_sizes(void)
{
    static rec_t ref[MAX_REC];
    static const size_t blocks[] = { 1, 7, 48, 4096 };
    make_frames(17);
    sim_cfg_t c = SIM_CFG_DEFAULT(48000.0f);
    c.noise_sigma = 0.1f * c.amplitude;
    size_t n = build(&c);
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
            CHECK_EQ_INT(g_rec[i].len, ref[i].len);
            CHECK_EQ_INT(g_rec[i].ok, ref[i].ok);
            CHECK(g_rec[i].len == ref[i].len && memcmp(g_rec[i].d, ref[i].d, ref[i].len) == 0);
        }
    }
}

static void test_levels_and_dc(void)
{
    make_frames(18);
    sim_cfg_t c = SIM_CFG_DEFAULT(48000.0f);
    c.amplitude = 300.0f;
    expect_all("amplitude 300", &c);

    c = (sim_cfg_t)SIM_CFG_DEFAULT(48000.0f);
    c.amplitude = 32000.0f;
    c.noise_sigma = 0.05f * c.amplitude;
    expect_all("amplitude 32000 clipped", &c);

    c = (sim_cfg_t)SIM_CFG_DEFAULT(48000.0f);
    c.dc_offset = 2000.0f;
    expect_all("DC +2000", &c);
}

/* sim_build restarts the modulator on mark for every frame, which corrupts the first
 * flag of a frame that follows another without a gap (the tone does not carry over).
 * A real transmitter is continuous, so build one bit stream: 30 flags, then every
 * frame with 1 flag before and 1 after (2 flags between frames), and modulate it
 * with sim_build_bits. The last frame gets 2 closing flags: the demodulator output lags
 * the input by about a bit, so a single flag at the very end of the signal is lost. */
static void test_back_to_back(void)
{
    enum { STREAM_BITS = NFRAMES * HDLC_TX_MAX_BITS(MAX_LEN, 1u, 1u) + 29u * 8u };
    static uint8_t stream[(STREAM_BITS + 7u) / 8u];
    static uint8_t one[(HDLC_TX_MAX_BITS(MAX_LEN, 30u, 1u) + 7u) / 8u];
    make_frames(19);
    size_t nbits = 0;
    for (size_t f = 0; f < NFRAMES; f++) {
        size_t nb = hdlc_tx_encode(g_fp[f], g_lens[f], f == 0 ? 30u : 1u,
                                   f == NFRAMES - 1u ? 2u : 1u, one,
                                   sizeof one * 8u);
        CHECK(nb > 0 && nbits + nb <= STREAM_BITS);
        if (nb == 0 || nbits + nb > STREAM_BITS) {
            return;
        }
        for (size_t i = 0; i < nb; i++, nbits++) {
            if (hdlc_bit_at(one, i)) {
                stream[nbits >> 3] |= (uint8_t)(1u << (nbits & 7));
            } else {
                stream[nbits >> 3] &= (uint8_t)~(1u << (nbits & 7));
            }
        }
    }
    sim_cfg_t c = SIM_CFG_DEFAULT(48000.0f);
    size_t n = sim_build_bits(&c, stream, nbits, g_sig, MAXS);
    CHECK(n < MAXS);
    run_blocks(48000.0f, n, 48);
    score_t s = score(NFRAMES);
    printf("back to back: matched %zu/%u good %zu bad %zu\n", s.matched, NFRAMES, s.good, s.bad);
    CHECK_EQ_INT(s.matched, NFRAMES);
    CHECK_EQ_INT(s.good, NFRAMES);
    CHECK_EQ_INT(s.bad, 0);
}

static void test_noise_only(void)
{
    sim_cfg_t c = SIM_CFG_DEFAULT(48000.0f);
    c.noise_sigma = 3000.0f;
    c.lead_samples = 30u * 48000u;
    size_t n = sim_build(&c, g_fp, g_lens, 0, g_sig, MAXS);
    CHECK_EQ_INT(n, c.lead_samples);
    uint32_t dropped = run_blocks(48000.0f, n, 48);
    printf("noise only 30 s: frames %zu dropped %u dcd on %zu\n", g_nrec, (unsigned)dropped,
           g_dcd_on);
    CHECK_EQ_INT(g_nrec, 0);
    CHECK_EQ_INT(g_dcd_on, 0);
    CHECK(dropped > 0); /* the gate dropped noise-born bad frames */
}

static uint8_t g_bad_bits[(HDLC_TX_MAX_BITS(60u, 30u, 2u) + 7u) / 8u];
static uint8_t g_bad_frame[40];

/* Encode a 40-byte frame (30 flags before, 2 after) and flip one bit in the middle of
 * the frame part whose neighbours are both 0, so no flag/abort appears and only the FCS
 * check fails. Returns the bit count. */
static size_t make_bad_fcs_bits(void)
{
    sim_random_frame(g_bad_frame, sizeof g_bad_frame);
    size_t nbits = hdlc_tx_encode(g_bad_frame, sizeof g_bad_frame, 30, 2, g_bad_bits,
                                  sizeof g_bad_bits * 8u);
    CHECK(nbits > 0);
    size_t i = nbits / 2;
    while (i + 1 < nbits &&
           !(hdlc_bit_at(g_bad_bits, i - 1) == 0 && hdlc_bit_at(g_bad_bits, i + 1) == 0)) {
        i++;
    }
    CHECK(i + 1 < nbits - 16u);
    g_bad_bits[i >> 3] ^= (uint8_t)(1u << (i & 7));
    return nbits;
}

static void test_bad_fcs_gated_by_dcd(void)
{
    size_t nbits = make_bad_fcs_bits();
    afsk_mod_t m;
    afsk_mod_cfg_t mc = AFSK_MOD_CFG_DEFAULT(48000.0f);
    afsk_mod_init(&m, &mc);
    afsk_mod_start(&m, g_bad_bits, nbits);
    size_t n = afsk_mod_fill(&m, g_sig, MAXS);
    memset(g_sig + n, 0, 4800u * sizeof g_sig[0]);
    n += 4800u;

    uint32_t dropped = run_blocks(48000.0f, n, 48);
    CHECK_EQ_INT(g_nrec, 1);
    CHECK(g_nrec >= 1 && !g_rec[0].ok);
    CHECK(g_nrec >= 1 && g_rec[0].len == sizeof g_bad_frame);
    CHECK_EQ_INT(dropped, MODEM_RX_1200_N - 1); /* the copies from the other slicers */
}

/* Deterministic drop path: the same bad-FCS bit stream is fed straight into the HDLC
 * receiver while the demodulator has seen no signal (DCD off): the frame must be
 * swallowed and counted, with no frame callback. */
static void test_bad_fcs_dropped_without_dcd(void)
{
    static modem_rx_t rx;
    modem_rx_cb_t cb = { on_frame, on_dcd, NULL };
    size_t nbits = make_bad_fcs_bits();
    modem_rx_init(&rx, 48000.0f, MODEM_SPEED_1200, &cb);
    sink_reset();
    CHECK(!afsk_demod_dcd(rx.ch[0].demod));
    for (size_t i = 0; i < nbits; i++) {
        hdlc_rx_bit(&rx.ch[0].hdlc, hdlc_bit_at(g_bad_bits, i));
    }
    modem_rx_stats_t st;
    modem_rx_get_stats(&rx, &st);
    g_stats = st;
    CHECK_EQ_INT(st.dropped, 1);
    CHECK_EQ_INT(g_nrec, 0);
}

static void test_dcd_callbacks(void)
{
    make_frames(20);
    sim_cfg_t c = SIM_CFG_DEFAULT(48000.0f);
    c.noise_sigma = 1000.0f;
    c.lead_samples = 24000;
    c.tail_samples = 48000;
    size_t n = sim_build(&c, g_fp, g_lens, 1, g_sig, MAXS);
    run_blocks(48000.0f, n, 48);
    CHECK_EQ_INT(g_nrec, 1);
    CHECK_EQ_INT(g_dcd_on, 1);
    CHECK_EQ_INT(g_dcd_off, 1);
    CHECK_EQ_INT(g_nev, 3);
    if (g_nev == 3) {
        CHECK(g_ev[0].is_dcd && g_ev[0].on);
        CHECK(!g_ev[1].is_dcd && g_ev[1].on);
        CHECK(g_ev[2].is_dcd && !g_ev[2].on);
    }
}

/* All-0xFF info: maximum bit stuffing, fewest transitions. DCD must stay on from its
 * rising edge (in the preamble) to each frame's closing flag. */
static void test_stuffing_heavy_payload(void)
{
    make_frames(21);
    for (size_t i = 0; i < NFRAMES; i++) {
        memset(g_frames[i] + 16, 0xFF, g_lens[i] - 16u);
    }
    sim_cfg_t c = SIM_CFG_DEFAULT(48000.0f);
    c.noise_sigma = 3000.0f;
    c.gap_samples = 12000; /* 250 ms of noise between frames: DCD drops and re-rises */
    size_t n = build(&c);
    CHECK(n < MAXS);
    run_blocks(48000.0f, n, 1);
    score_t s = score(NFRAMES);
    printf("stuffing heavy: matched %zu/%u good %zu bad %zu dcd on %zu off %zu\n", s.matched,
           NFRAMES, s.good, s.bad, g_dcd_on, g_dcd_off);
    CHECK_EQ_INT(s.matched, NFRAMES);
    CHECK_EQ_INT(s.good, NFRAMES);
    CHECK_EQ_INT(s.bad, 0);

    /* For every frame callback: the last DCD edge before it must be an "on" (so DCD
     * is on now) and must lie at least (len + 2) * 8 bit times earlier, i.e. DCD has
     * not dropped anywhere inside the frame body. */
    size_t last_on_t = 0;
    bool dcd = false;
    size_t k = 0;
    for (size_t i = 0; i < g_nev && i < MAX_EV; i++) {
        if (g_ev[i].is_dcd) {
            dcd = g_ev[i].on;
            last_on_t = g_ev[i].t;
        } else {
            CHECK(dcd);
            size_t body = (g_rec[k < MAX_REC ? k : 0].len + 2u) * 8u * 40u;
            CHECK(g_ev[i].t >= last_on_t + body);
            k++;
        }
    }
    CHECK_EQ_INT(k, NFRAMES);
}

/* Several 1200 slicers decode a clean frame more than once: reported once, copies counted. */
static void test_1200_slicers_no_duplicates(void)
{
    make_frames(21);
    sim_cfg_t c = SIM_CFG_DEFAULT(48000.0f);
    expect_all("clean, several slicers", &c);
    printf("  duplicates %u\n", (unsigned)g_stats.duplicates);
    CHECK(g_stats.duplicates >= NFRAMES);
}

/* Near the noise limit slicers disagree: a frame one slicer decoded well must not also be
 * reported bad by another (ERROR LED), and one bad frame is reported once, not per slicer. */
typedef struct {
    size_t good, bad, twins, bad_pairs;
} twin_count_t;

/* Count the frame events of the last run into r. */
static void twin_count(twin_count_t *r)
{
    const size_t near = 8u * 40u; /* 8 bits at 48 kHz */
    size_t ne = g_nev < MAX_EV ? g_nev : MAX_EV;
    for (size_t i = 0; i < ne; i++) {
        if (g_ev[i].is_dcd) {
            continue;
        }
        g_ev[i].on ? r->good++ : r->bad++;
        for (size_t j = 0; j < ne; j++) {
            if (j == i || g_ev[j].is_dcd) {
                continue;
            }
            size_t dt = g_ev[i].t > g_ev[j].t ? g_ev[i].t - g_ev[j].t : g_ev[j].t - g_ev[i].t;
            if (dt > near) {
                continue;
            }
            if (!g_ev[i].on && g_ev[j].on) {
                r->twins++;
            } else if (!g_ev[i].on && !g_ev[j].on && j > i) {
                r->bad_pairs++;
            }
        }
    }
}

static void test_1200_bad_twin_dropped(void)
{
    twin_count_t hold = { 0, 0, 0, 0 }, no_hold = { 0, 0, 0, 0 };
    for (uint32_t seed = 0; seed < 6u; seed++) {
        make_frames(30u + seed);
        sim_cfg_t c = SIM_CFG_DEFAULT(48000.0f);
        c.noise_sigma = 0.9f * c.amplitude;
        c.seed = 100u + seed;
        size_t n = build(&c);
        CHECK(n < MAXS);
        run_blocks(c.fs, n, 48);
        twin_count(&hold);
        /* Control on the same signal: without the one-bit hold there are twins / bad copies. */
        g_no_hold = true;
        run_blocks(c.fs, n, 48);
        g_no_hold = false;
        twin_count(&no_hold);
    }
    printf("  noise 0.9A x6: good %zu bad %zu twins %zu bad pairs %zu\n", hold.good, hold.bad,
           hold.twins, hold.bad_pairs);
    printf("  noise 0.9A x6 (no hold): good %zu bad %zu twins %zu bad pairs %zu\n", no_hold.good,
           no_hold.bad, no_hold.twins, no_hold.bad_pairs);
    CHECK(hold.good > 0u && hold.bad > 0u); /* the level really is at the edge */
    CHECK_EQ_INT(hold.twins, 0);
    CHECK_EQ_INT(hold.bad_pairs, 0);
    CHECK(no_hold.twins + no_hold.bad_pairs > 0u);
}


/* pending_mask follows pending_len sample by sample through bad/good twin traffic, stays 0
 * without the hold, and is 0 after a reset. */
static void test_pending_mask_1200(void)
{
    size_t nonzero = 0;
    for (uint32_t seed = 0; seed < 6u; seed++) {
        make_frames(30u + seed);
        sim_cfg_t c = SIM_CFG_DEFAULT(48000.0f);
        c.noise_sigma = 0.9f * c.amplitude;
        c.seed = 100u + seed;
        size_t n = build(&c);
        CHECK(n < MAXS);
        run_blocks(c.fs, n, 1);
        CHECK_EQ_INT(g_mask_wrong, 0);
        nonzero += g_mask_nonzero;
        modem_rx_reset(g_rxp);
        CHECK_EQ_INT(g_rxp->pending_mask, 0);
        g_no_hold = true;
        run_blocks(c.fs, n, 1);
        g_no_hold = false;
        CHECK_EQ_INT(g_mask_wrong, 0);
        CHECK_EQ_INT(g_mask_nonzero, 0);
    }
    printf("  samples with a held bad frame: %zu\n", nonzero);
    CHECK(nonzero > 0u);
}

/* A reset while a bad frame is held clears the mask with the frame, and the mask keeps
 * following pending_len on the traffic after the reset. */
static void test_pending_mask_reset_held(void)
{
    static modem_rx_t rx;
    modem_rx_cb_t cb = { on_frame, on_dcd, NULL };
    size_t resets = 0, wrong = 0;
    for (uint32_t seed = 0; seed < 6u && resets == 0u; seed++) {
        make_frames(30u + seed);
        sim_cfg_t c = SIM_CFG_DEFAULT(48000.0f);
        c.noise_sigma = 0.9f * c.amplitude;
        c.seed = 100u + seed;
        size_t n = build(&c);
        CHECK(n < MAXS);
        modem_rx_init(&rx, c.fs, MODEM_SPEED_1200, &cb);
        sink_reset();
        for (size_t i = 0; i < n; i++) {
            g_pos = i;
            modem_rx_process(&rx, g_sig + i, 1);
            if (resets == 0u && rx.pending_mask != 0) {
                modem_rx_reset(&rx);
                resets++;
                CHECK_EQ_INT(rx.pending_mask, 0);
                CHECK_EQ_INT(expect_mask(&rx), 0);
            }
            wrong += rx.pending_mask != expect_mask(&rx);
        }
    }
    CHECK_EQ_INT(resets, 1);
    CHECK_EQ_INT(wrong, 0);
}

/* Single active speed: ch[0..nchan) all belong to the configured speed. */
static void test_channel_layout(void)
{
    static modem_rx_t rx;
    modem_rx_cb_t cb = { on_frame, on_dcd, NULL };
    modem_rx_init(&rx, 48000.0f, MODEM_SPEED_1200, &cb);
    CHECK_EQ_INT(rx.nchan, MODEM_RX_1200_N);
    for (int k = 0; k < rx.nchan; k++) {
        CHECK_EQ_INT(rx.ch[k].speed, MODEM_SPEED_1200);
    }
    modem_rx_set_speed(&rx, MODEM_SPEED_300);
    CHECK_EQ_INT(rx.nchan, MODEM_RX_300_N);
    for (int k = 0; k < rx.nchan; k++) {
        CHECK_EQ_INT(rx.ch[k].speed, MODEM_SPEED_300);
    }
}

/* Input twist: the 1200 slicer gains scale by 10^(-db/60) (one third of db, see modem_rx.h). */
static void test_twist_gains(void)
{
    static modem_rx_t rx;
    static const float base[MODEM_RX_1200_N] = MODEM_RX_1200_GAINS;
    modem_rx_cb_t cb = { on_frame, on_dcd, NULL };
    modem_rx_init(&rx, 48000.0f, MODEM_SPEED_1200, &cb);
    modem_rx_set_twist(&rx, 6);
    for (int k = 0; k < MODEM_RX_1200_N; k++) {
        CHECK(fabsf(rx.u.m1200.demod.slicer[k].gain - base[k] * 0.79433f) < base[k] * 0.001f);
    }
    modem_rx_set_twist(&rx, 20);
    for (int k = 0; k < MODEM_RX_1200_N; k++) {
        CHECK(fabsf(rx.u.m1200.demod.slicer[k].gain - base[k] * 0.70795f) < base[k] * 0.001f);
    }
    modem_rx_set_twist(&rx, -10);
    for (int k = 0; k < MODEM_RX_1200_N; k++) {
        CHECK(fabsf(rx.u.m1200.demod.slicer[k].gain - base[k] * 1.12202f) < base[k] * 0.001f);
    }
    modem_rx_set_twist(&rx, 0);
    for (int k = 0; k < MODEM_RX_1200_N; k++) {
        CHECK(rx.u.m1200.demod.slicer[k].gain == base[k]);
    }
    modem_rx_set_speed(&rx, MODEM_SPEED_300);
    modem_rx_set_twist(&rx, 6);
    for (int k = 0; k < MODEM_RX_300_N; k++) {
        CHECK(rx.u.m300.demod[k].slicer[0].gain == 1.0f); /* 300 baud untouched */
    }
}

static void copy_events(ev_t *dst, size_t *n)
{
    *n = g_nev < MAX_EV ? g_nev : MAX_EV;
    memcpy(dst, g_ev, *n * sizeof *dst);
}

static void test_twist_zero_identical(void)
{
    static ev_t a[MAX_EV], b[MAX_EV];
    size_t na, nb;
    make_frames(40);
    sim_cfg_t c = SIM_CFG_DEFAULT(48000.0f);
    c.noise_sigma = 0.6f * c.amplitude;
    c.seed = 41;
    size_t n = build(&c);
    CHECK(n < MAXS);
    run_blocks(c.fs, n, 48);
    copy_events(a, &na);
    g_twist_pre[0] = 6;
    g_twist_pre[1] = 0;
    g_ntwist = 2;
    run_blocks(c.fs, n, 48);
    g_ntwist = 0;
    copy_events(b, &nb);
    CHECK(na == nb);
    CHECK(na > 0u && memcmp(a, b, na * sizeof a[0]) == 0);
}

/* Space 9 dB weak (heavy de-emphasis): positive twist favours space and decodes at least as
 * many frames as negative twist. */
static void test_twist_helps_weak_space(void)
{
    size_t plus = 0, minus = 0;
    for (uint32_t seed = 0; seed < 6u; seed++) {
        make_frames(50u + seed);
        sim_cfg_t c = SIM_CFG_DEFAULT(48000.0f);
        c.space_gain = 0.355f;
        c.noise_sigma = 0.35f * c.amplitude;
        c.seed = 200u + seed;
        size_t n = build(&c);
        CHECK(n < MAXS);
        for (int t = 0; t < 2; t++) {
            g_twist_pre[0] = t == 0 ? 6 : -3;
            g_ntwist = 1;
            run_blocks(c.fs, n, 48);
            g_ntwist = 0;
            score_t s = score(NFRAMES);
            if (t == 0) {
                plus += s.matched;
            } else {
                minus += s.matched;
            }
        }
    }
    printf("  space -9 dB: twist +6 -> %zu frames, twist -3 -> %zu\n", plus, minus);
    CHECK(plus >= minus);
    CHECK(plus > 0u);
}

/* After noise, a reset leaves the receiver byte for byte as a full init of the same object
 * (statistics aside; same object, since the channels point into it): the reset keeps the derived
 * constants instead of recomputing them, and must clear the rest. */
static void test_reset_matches_fresh_init(void)
{
    static modem_rx_t rx, after_reset;
    modem_rx_cb_t cb = { on_frame, on_dcd, NULL };
    modem_rx_init(&rx, 48000.0f, MODEM_SPEED_1200, &cb);
    int16_t blk[48];
    uint32_t seed = 5u;
    for (int n = 0; n < 3000; n++) {
        for (int i = 0; i < 48; i++) {
            seed = seed * 1103515245u + 12345u;
            blk[i] = (int16_t)(seed >> 16);
        }
        modem_rx_process(&rx, blk, 48u);
    }
    modem_rx_reset(&rx);
    after_reset = rx;
    modem_rx_init(&rx, 48000.0f, MODEM_SPEED_1200, &cb);
    rx.stats = after_reset.stats;
    CHECK(memcmp(&rx, &after_reset, sizeof rx) == 0);
}

static void test_reset_keeps_stats(void)
{
    static modem_rx_t rx;
    modem_rx_cb_t cb = { on_frame, on_dcd, NULL };
    modem_rx_init(&rx, 48000.0f, MODEM_SPEED_1200, &cb);
    rx.stats.dropped = 7u;
    rx.stats.duplicates = 3u;
    modem_rx_reset(&rx);
    modem_rx_stats_t st;
    modem_rx_get_stats(&rx, &st);
    CHECK_EQ_INT(st.dropped, 7);
    CHECK_EQ_INT(st.duplicates, 3);
    CHECK(rx.t == 0u && !rx.dcd);
}

static size_t g_hook_calls;

static void count_hook(void *ctx, float mark, float space, bool dcd)
{
    (void)ctx;
    (void)mark;
    (void)space;
    (void)dcd;
    g_hook_calls++;
}

static void test_reset_keeps_hook_and_twist(void)
{
    static modem_rx_t rx, ref;
    static int16_t zeros[480];
    modem_rx_cb_t cb = { on_frame, on_dcd, NULL };
    modem_rx_init(&ref, 48000.0f, MODEM_SPEED_1200, &cb);
    modem_rx_set_twist(&ref, 6);
    modem_rx_init(&rx, 48000.0f, MODEM_SPEED_1200, &cb);
    modem_rx_set_twist(&rx, 6);
    modem_rx_set_level_hook(&rx, count_hook, NULL);
    modem_rx_reset(&rx);
    for (int k = 0; k < MODEM_RX_1200_N; k++) {
        CHECK(rx.u.m1200.demod.slicer[k].gain == ref.u.m1200.demod.slicer[k].gain);
    }
    g_hook_calls = 0;
    modem_rx_process(&rx, zeros, 480u);
    CHECK_EQ_INT(g_hook_calls, 480);
}

static uint32_t g_clock;

static uint32_t fake_clock(void)
{
    g_clock += 10u;
    return g_clock;
}

/* Stage profile: in 1200 mode band-pass runs once per 16-sample chunk and path300 is 0;
 * in 300 mode bpf is 0 and path300 runs once per decimated sample (every 4th input). */
static void test_stage_profile(void)
{
    static modem_rx_t rx;
    static int16_t zeros[48];
    modem_rx_cb_t cb = { on_frame, on_dcd, NULL };
    modem_rx_prof_t p;
    modem_rx_init(&rx, 48000.0f, MODEM_SPEED_1200, &cb);
    modem_rx_process(&rx, zeros, 48u);
    modem_rx_get_prof(&rx, &p);
    CHECK(p.bpf == 0u && p.path300 == 0u);
    modem_rx_set_clock(&rx, fake_clock);
    modem_rx_reset(&rx);
    modem_rx_process(&rx, zeros, 48u);
    modem_rx_get_prof(&rx, &p);
    CHECK_EQ_INT(p.bpf, 3 * 10);
    CHECK_EQ_INT(p.path300, 0);
    modem_rx_process(&rx, zeros, 20u); /* the profile is of the last call only */
    modem_rx_get_prof(&rx, &p);
    CHECK_EQ_INT(p.bpf, 2 * 10);
    CHECK_EQ_INT(p.path300, 0);

    modem_rx_set_speed(&rx, MODEM_SPEED_300);
    modem_rx_process(&rx, zeros, 48u);
    modem_rx_get_prof(&rx, &p);
    CHECK_EQ_INT(p.bpf, 0);
    CHECK_EQ_INT(p.path300, 12 * 10);
    modem_rx_process(&rx, zeros, 20u);
    modem_rx_get_prof(&rx, &p);
    CHECK_EQ_INT(p.bpf, 0);
    CHECK_EQ_INT(p.path300, 5 * 10);
}

static void test_bpf_on_48k_44k(void)
{
    static modem_rx_t rx;
    modem_rx_cb_t cb = { on_frame, on_dcd, NULL };
    modem_rx_init(&rx, 48000.0f, MODEM_SPEED_1200, &cb);
    CHECK(rx.bpf_on);
    CHECK_EQ_INT(rx.u.m1200.bpf.ntaps,
                 bpf_fir_taps(48000.0f, 1200.0f, MODEM_RX_BPF_BITS)); /* 177 at 4.4 */
    modem_rx_init(&rx, 44100.0f, MODEM_SPEED_1200, &cb);
    CHECK(rx.bpf_on);
    CHECK_EQ_INT(rx.u.m1200.bpf.ntaps, bpf_fir_taps(44100.0f, 1200.0f, MODEM_RX_BPF_BITS)); /* 161 */
}

/* Below ~5.8 kHz the upper band edge is too close to Nyquist: the filter is bypassed and the
 * receiver initialises and runs (no abort). Decoding is not asserted: the 1200 demod does not
 * decode clean frames at fs <= 5.76 kHz even without the filter (measured 2026-12-03: 0 of 20
 * at 4800, 5600 and 5760 Hz, same as main). */
static void test_bpf_bypass_low_fs(void)
{
    const float fss[] = { 4800.0f, floorf(MODEM_RX_BPF_HI_HZ / 0.45f) }; /* 5777 Hz at 2600 */
    for (int i = 0; i < 2; i++) {
        static modem_rx_t rx;
        modem_rx_cb_t cb = { on_frame, on_dcd, NULL };
        modem_rx_init(&rx, fss[i], MODEM_SPEED_1200, &cb);
        CHECK(!rx.bpf_on);
        CHECK(rx.u.m1200.demod.hpf_pole == rx.u.m1200.demod.hpf_pole); /* initialised, not NaN */
        make_frames(15);
        sim_cfg_t c = SIM_CFG_DEFAULT(fss[i]);
        (void)run_cfg(&c);
    }
}

static void test_bpf_reset_clears(void)
{
    static modem_rx_t rx;
    static int16_t loud[200];
    modem_rx_cb_t cb = { on_frame, on_dcd, NULL };
    modem_rx_init(&rx, 48000.0f, MODEM_SPEED_1200, &cb);
    for (int i = 0; i < 200; i++) {
        loud[i] = (int16_t)(i % 2 ? 12000 : -12000);
    }
    modem_rx_process(&rx, loud, 200u);
    /* reset keeps the coefficients (recomputing them in soft double takes 10-20 ms on the M4
     * and would stall the modem task): a marker in coef[0] survives */
    const float c0 = rx.u.m1200.bpf.coef[0];
    rx.u.m1200.bpf.coef[0] = 12345.0f;
    modem_rx_reset(&rx);
    CHECK(rx.u.m1200.bpf.coef[0] == 12345.0f);
    rx.u.m1200.bpf.coef[0] = c0;
    CHECK(rx.bpf_on);
    int nonzero = 0;
    for (size_t i = 0; i < sizeof rx.u.m1200.bpf.hist / sizeof rx.u.m1200.bpf.hist[0]; i++) {
        nonzero += rx.u.m1200.bpf.hist[i] != 0;
    }
    CHECK_EQ_INT(nonzero, 0);
}

/* modem_rx sets the 1200 high-pass corner in its own config copy; the afsk_demod default
 * stays 900 Hz (without a band-pass in front, 30 Hz is wrong for de-emphasized audio). */
static void test_hpf_corner_1200(void)
{
    static modem_rx_t rx;
    static afsk_demod_t ref;
    modem_rx_cb_t cb = { on_frame, on_dcd, NULL };
    modem_rx_init(&rx, 48000.0f, MODEM_SPEED_1200, &cb);
    afsk_demod_cfg_t c = AFSK_DEMOD_CFG_1200(48000.0f);
    CHECK(c.hpf_corner_hz == 900.0f);
    c.hpf_corner_hz = MODEM_RX_1200_HPF_HZ;
    afsk_demod_init(&ref, &c, NULL, NULL);
    CHECK(rx.u.m1200.demod.hpf_pole == ref.hpf_pole);
}

typedef struct {
    size_t count;
    size_t skip;
    uint64_t sum_abs;
    size_t sum_n;
} bpf_hook_acc_t;

static void on_bpf_acc(void *ctx, const int16_t *samples, size_t n)
{
    bpf_hook_acc_t *a = ctx;
    for (size_t i = 0; i < n; i++) {
        a->count++;
        if (a->count > a->skip) {
            int32_t v = samples[i];
            a->sum_abs += (uint32_t)(v < 0 ? -v : v);
            a->sum_n++;
        }
    }
}

static void test_bpf_hook_count_and_reset(void)
{
    static modem_rx_t rx;
    modem_rx_cb_t cb = { on_frame, on_dcd, NULL };
    modem_rx_init(&rx, 48000.0f, MODEM_SPEED_1200, &cb);
    bpf_hook_acc_t acc = { 0 };
    modem_rx_set_bpf_hook(&rx, on_bpf_acc, &acc);
    memset(g_sig, 0, 480u * sizeof g_sig[0]);
    modem_rx_process(&rx, g_sig, 480u);
    CHECK_EQ_INT(acc.count, 480);

    modem_rx_reset(&rx);
    modem_rx_process(&rx, g_sig, 480u);
    CHECK_EQ_INT(acc.count, 960);

    modem_rx_set_bpf_hook(&rx, NULL, NULL);
    modem_rx_process(&rx, g_sig, 480u);
    CHECK_EQ_INT(acc.count, 960);
}

static void test_bpf_hook_rejects_50hz_hum(void)
{
    static modem_rx_t rx;
    modem_rx_cb_t cb = { on_frame, on_dcd, NULL };
    modem_rx_init(&rx, 48000.0f, MODEM_SPEED_1200, &cb);

    /* 50 Hz mains hum at 30 % FS (amp = 9830) -> heavily attenuated (< 2 % FS = 655). */
    for (size_t i = 0; i < 4800u; i++) {
        g_sig[i] = (int16_t)(9830.0 * sin(2.0 * 3.14159265358979323846 * 50.0 * (double)i / 48000.0));
    }
    bpf_hook_acc_t hum = { .skip = 256u };
    modem_rx_set_bpf_hook(&rx, on_bpf_acc, &hum);
    modem_rx_process(&rx, g_sig, 4800u);
    uint32_t hum_rms = (uint32_t)((hum.sum_abs / hum.sum_n) * 5u / 4u);
    CHECK(hum_rms < 655u);

    /* 1700 Hz in-band tone at 15 % FS (amp = 4915) -> inside OK band (2621..7208). */
    modem_rx_reset(&rx);
    for (size_t i = 0; i < 4800u; i++) {
        g_sig[i] = (int16_t)(4915.0 * sin(2.0 * 3.14159265358979323846 * 1700.0 * (double)i / 48000.0));
    }
    bpf_hook_acc_t tone = { .skip = 256u };
    modem_rx_set_bpf_hook(&rx, on_bpf_acc, &tone);
    modem_rx_process(&rx, g_sig, 4800u);
    uint32_t tone_rms = (uint32_t)((tone.sum_abs / tone.sum_n) * 5u / 4u);
    CHECK(tone_rms >= 2621u && tone_rms <= 7208u);
}

static void test_sizeof_union(void)
{
    printf("  sizeof(modem_rx_t) = %zu bytes\n", sizeof(modem_rx_t));
    CHECK(sizeof(modem_rx_t) <= 7200u);
}

typedef struct {
    size_t good;
    modem_speed_t last_speed;
    size_t last_len;
    uint8_t last_frame[HDLC_MAX_FRAME];
} speed_sink_t;

static void on_frame_any(void *ctx, modem_speed_t speed, const uint8_t *f, size_t len, bool ok)
{
    speed_sink_t *s = ctx;
    if (ok) {
        s->good++;
        s->last_speed = speed;
        s->last_len = len;
        memcpy(s->last_frame, f, len);
    }
}

static void test_set_speed_roundtrip(void)
{
    static modem_rx_t rx;
    static const float base[MODEM_RX_1200_N] = MODEM_RX_1200_GAINS;
    speed_sink_t sk = { 0 };
    bpf_hook_acc_t bacc = { 0 };
    modem_rx_cb_t cb = { on_frame_any, NULL, &sk };
    uint8_t f1200[40], f300[40];
    rng_seed(77);
    sim_random_frame(f1200, sizeof f1200);
    sim_random_frame(f300, sizeof f300);
    const uint8_t *p1200[1] = { f1200 };
    const uint8_t *p300[1] = { f300 };
    size_t l1200[1] = { sizeof f1200 };
    size_t l300[1] = { sizeof f300 };

    sim_cfg_t c12 = SIM_CFG_DEFAULT(48000.0f);
    size_t n12 = sim_build(&c12, p1200, l1200, 1, g_sig, MAXS);
    CHECK(n12 > 0u && n12 < MAXS);

    modem_rx_init(&rx, 48000.0f, MODEM_SPEED_1200, &cb);
    CHECK_EQ_INT(modem_rx_speed(&rx), MODEM_SPEED_1200);
    modem_rx_set_twist(&rx, 6);
    modem_rx_set_bpf_hook(&rx, on_bpf_acc, &bacc);
    modem_rx_set_level_hook(&rx, count_hook, NULL);
    g_hook_calls = 0;

    for (size_t i = 0; i < n12; i += 48u) {
        modem_rx_process(&rx, g_sig + i, n12 - i < 48u ? n12 - i : 48u);
    }
    CHECK_EQ_INT(sk.good, 1);
    CHECK_EQ_INT(sk.last_speed, MODEM_SPEED_1200);
    CHECK(sk.last_len == sizeof f1200 && memcmp(sk.last_frame, f1200, sizeof f1200) == 0);
    CHECK(bacc.count == n12);
    CHECK(g_hook_calls == n12);

    /* Switch to 300: 1200 signal must not decode, 300 signal must decode, bpf_fn still fires. */
    modem_rx_set_speed(&rx, MODEM_SPEED_300);
    CHECK_EQ_INT(modem_rx_speed(&rx), MODEM_SPEED_300);
    sk.good = 0;
    size_t b_before = bacc.count;
    for (size_t i = 0; i < n12; i += 48u) {
        modem_rx_process(&rx, g_sig + i, n12 - i < 48u ? n12 - i : 48u);
    }
    CHECK_EQ_INT(sk.good, 0);
    CHECK(bacc.count > b_before);

    sim_cfg_t c300 = SIM_CFG_300(48000.0f);
    size_t n300 = sim_build(&c300, p300, l300, 1, g_sig, MAXS);
    CHECK(n300 > 0u && n300 < MAXS);
    for (size_t i = 0; i < n300; i += 48u) {
        modem_rx_process(&rx, g_sig + i, n300 - i < 48u ? n300 - i : 48u);
    }
    CHECK_EQ_INT(sk.good, 1);
    CHECK_EQ_INT(sk.last_speed, MODEM_SPEED_300);
    CHECK(sk.last_len == sizeof f300 && memcmp(sk.last_frame, f300, sizeof f300) == 0);

    /* Switch back to 1200: twist +6 re-applied, level hook active, 1200 frame decodes again. */
    modem_rx_set_speed(&rx, MODEM_SPEED_1200);
    CHECK_EQ_INT(modem_rx_speed(&rx), MODEM_SPEED_1200);
    CHECK_EQ_INT(rx.twist, 6);
    for (int k = 0; k < MODEM_RX_1200_N; k++) {
        CHECK(fabsf(rx.u.m1200.demod.slicer[k].gain - base[k] * 0.79433f) < base[k] * 0.001f);
    }
    n12 = sim_build(&c12, p1200, l1200, 1, g_sig, MAXS);
    sk.good = 0;
    g_hook_calls = 0;
    for (size_t i = 0; i < n12; i += 48u) {
        modem_rx_process(&rx, g_sig + i, n12 - i < 48u ? n12 - i : 48u);
    }
    CHECK_EQ_INT(sk.good, 1);
    CHECK_EQ_INT(sk.last_speed, MODEM_SPEED_1200);
    CHECK(g_hook_calls == n12);
}

static void test_fx25_clean_dedup_and_error_recovery(void)
{
    static uint8_t frame[46] = {
        'A' << 1, 'P' << 1, 'R' << 1, 'S' << 1, ' ' << 1, ' ' << 1, 0x60,
        'N' << 1, '0' << 1, 'C' << 1, 'A' << 1, 'L' << 1, 'L' << 1, 0x61,
        0x03, 0xF0
    };
    for (size_t i = 16; i < sizeof frame; i++) {
        frame[i] = (uint8_t)('A' + (i % 26));
    }
    uint8_t fx[FX25_MAX_TX_BYTES];
    size_t fx_len = fx25_tx_encode(FX25_MODE_AUTO, frame, sizeof frame, fx);
    CHECK(fx_len > FX25_TAG_BYTES);

    /* Build bit stream: 30 flags + FX.25 packet + 4 trailing flags. */
    uint8_t stream[320];
    memset(stream, 0x7E, 30);
    memcpy(stream + 30, fx, fx_len);
    memset(stream + 30 + fx_len, 0x7E, 4);
    size_t nbits = (30u + fx_len + 4u) * 8u;

    /* 1) Clean FX.25 at 1200 baud: decoded cleanly and reported ONCE (deduped against HDLC). */
    sim_cfg_t c12 = SIM_CFG_DEFAULT(48000.0f);
    size_t n = sim_build_bits(&c12, stream, nbits, g_sig, MAXS);
    CHECK(n > 0u && n < MAXS);

    static modem_rx_t rx;
    g_nrec = 0;
    modem_rx_cb_t cb = { .frame = on_frame, .dcd = NULL, .ctx = NULL };
    modem_rx_init(&rx, 48000.0f, MODEM_SPEED_1200, &cb);
    for (size_t i = 0; i < n; i += 48u) {
        modem_rx_process(&rx, g_sig + i, n - i < 48u ? n - i : 48u);
    }
    size_t good = 0;
    for (size_t i = 0; i < g_nrec; i++) {
        if (g_rec[i].ok && g_rec[i].len == sizeof frame &&
            memcmp(g_rec[i].d, frame, sizeof frame) == 0) {
            good++;
        }
    }
    CHECK_EQ_INT(good, 1);
    modem_rx_stats_t st;
    modem_rx_get_stats(&rx, &st);
    CHECK(st.fx25_ok >= 1u);

    /* 2) Corrupted FX.25 (6 bytes flipped inside data -> plain HDLC fails, RS recovers). */
    for (int e = 0; e < 6; e++) {
        stream[30u + FX25_TAG_BYTES + 20u + (size_t)e * 3u] ^= 0x5Au;
    }
    n = sim_build_bits(&c12, stream, nbits, g_sig, MAXS);
    g_nrec = 0;
    modem_rx_reset(&rx);
    modem_rx_stats_t st_after_reset;
    modem_rx_get_stats(&rx, &st_after_reset);
    CHECK_EQ_INT(st_after_reset.fx25_ok, st.fx25_ok); /* reset keeps stats */

    for (size_t i = 0; i < n; i += 48u) {
        modem_rx_process(&rx, g_sig + i, n - i < 48u ? n - i : 48u);
    }
    good = 0;
    for (size_t i = 0; i < g_nrec; i++) {
        if (g_rec[i].ok && g_rec[i].len == sizeof frame &&
            memcmp(g_rec[i].d, frame, sizeof frame) == 0) {
            good++;
        }
    }
    CHECK_EQ_INT(good, 1);
    modem_rx_get_stats(&rx, &st);
    CHECK(st.fx25_err_bytes >= 6u);
}

int main(void)
{
    test_bpf_on_48k_44k();
    test_bpf_bypass_low_fs();
    test_bpf_reset_clears();
    test_hpf_corner_1200();
    test_bpf_hook_count_and_reset();
    test_bpf_hook_rejects_50hz_hum();
    test_twist_gains();
    test_reset_matches_fresh_init();
    test_reset_keeps_stats();
    test_reset_keeps_hook_and_twist();
    test_twist_zero_identical();
    test_twist_helps_weak_space();
    test_clean_all_frames();
    test_clean_44k1();
    test_noise_levels();
    test_twist_pm6db();
    test_baud_offset_pm1pct();
    test_short_preamble();
    test_block_sizes();
    test_levels_and_dc();
    test_back_to_back();
    test_noise_only();
    test_bad_fcs_gated_by_dcd();
    test_bad_fcs_dropped_without_dcd();
    test_dcd_callbacks();
    test_stuffing_heavy_payload();
    test_1200_slicers_no_duplicates();
    test_1200_bad_twin_dropped();
    test_stage_profile();
    test_pending_mask_1200();
    test_pending_mask_reset_held();
    test_channel_layout();
    test_sizeof_union();
    test_set_speed_roundtrip();
    test_fx25_clean_dedup_and_error_recovery();
    return test_summary("test_modem_rx");
}
