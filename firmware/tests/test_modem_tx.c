/* PC unit tests for app/modem/modem_tx (loopback through modem_rx). */
#include "modem_tx.h"

#include "modem_rx.h"
#include "sim.h"
#include "test_util.h"

#include <string.h>

#define FS   48000.0f
#define BLK  48u
#define MAXB 50000u               /* blocks per recording (50 s) */
#define MAXS ((size_t)MAXB * BLK) /* samples per recording */

/* ---- fake FIFO source ---- */
typedef struct {
    uint8_t port[8];
    size_t len[8];
    uint8_t data[8][KISS_MAX_DATA];
    int head, n;
} fifo_t;

static fifo_t g_fifo;

static bool fifo_peek(void *ctx, uint8_t *port, const uint8_t **data, size_t *len)
{
    fifo_t *f = ctx;
    if (f->head >= f->n) {
        return false;
    }
    *port = f->port[f->head];
    *data = f->data[f->head];
    *len = f->len[f->head];
    return true;
}

static void fifo_pop(void *ctx)
{
    fifo_t *f = ctx;
    if (f->head < f->n) {
        f->head++;
    }
}

static const modem_tx_src_t g_src = { fifo_peek, fifo_pop, &g_fifo };

static void fifo_push(uint8_t port, size_t len, uint8_t seed_byte)
{
    fifo_t *f = &g_fifo;
    f->port[f->n] = port;
    f->len[f->n] = len;
    sim_random_frame(f->data[f->n], len);
    f->data[f->n][len - 1] = seed_byte; /* make frames distinct */
    f->n++;
}

/* ---- recording ---- */
static modem_tx_t g_tx;
static modem_speed_t g_speed;
static kiss_params_t g_par[KISS_PORTS];
static int16_t g_out[MAXS];
static bool g_ptt[MAXB];
static size_t g_nb; /* blocks recorded */

static void setup_speed(modem_speed_t speed, uint8_t txdelay, uint8_t persist, uint8_t slot,
                        uint8_t txtail)
{
    memset(&g_fifo, 0, sizeof g_fifo);
    for (unsigned p = 0; p < KISS_PORTS; p++) {
        g_par[p].txdelay = txdelay;
        g_par[p].persist = persist;
        g_par[p].slot_time = slot;
        g_par[p].txtail = txtail;
        g_par[p].full_duplex = 0;
    }
    g_speed = speed;
    modem_tx_init(&g_tx, FS, speed, &g_src, 777u);
    g_nb = 0;
}

static void setup(uint8_t txdelay, uint8_t persist, uint8_t slot, uint8_t txtail)
{
    setup_speed(MODEM_SPEED_1200, txdelay, persist, slot, txtail);
}

static bool step(bool dcd)
{
    bool ptt = modem_tx_process(&g_tx, g_par, dcd, &g_out[g_nb * BLK], BLK);
    g_ptt[g_nb] = ptt;
    g_nb++;
    return ptt;
}

static void run(size_t blocks, bool dcd)
{
    for (size_t i = 0; i < blocks && g_nb < MAXB; i++) {
        step(dcd);
    }
}

/* Run until the transmitter has been idle (no PTT, FIFO empty) for 10 blocks. */
static void run_until_idle(void)
{
    unsigned quiet = 0;
    while (g_nb < MAXB && quiet < 10u) {
        bool ptt = step(false);
        quiet = (!ptt && g_fifo.head >= g_fifo.n) ? quiet + 1u : 0u;
    }
}

static bool block_has_audio(size_t b)
{
    for (size_t i = 0; i < BLK; i++) {
        if (g_out[b * BLK + i] != 0) {
            return true;
        }
    }
    return false;
}

/* ---- loopback receiver ---- */
typedef struct {
    int n;
    modem_speed_t speed[8];
    size_t len[8];
    uint8_t data[8][KISS_MAX_DATA];
} rxrec_t;

static rxrec_t g_rx;
static modem_rx_t g_mrx;

static void on_frame(void *ctx, modem_speed_t speed, const uint8_t *frame, size_t len,
                     bool fcs_ok)
{
    rxrec_t *r = ctx;
    if (!fcs_ok || r->n >= 8) {
        return;
    }
    r->speed[r->n] = speed;
    r->len[r->n] = len;
    memcpy(r->data[r->n], frame, len);
    r->n++;
}

static void decode_recording(void)
{
    static const modem_rx_cb_t cb = { on_frame, NULL, &g_rx };
    memset(&g_rx, 0, sizeof g_rx);
    modem_rx_init(&g_mrx, FS, g_speed, &cb);
    modem_rx_process(&g_mrx, g_out, g_nb * BLK);
    static const int16_t silence[4800];
    modem_rx_process(&g_mrx, silence, 4800);
}

static bool rx_matches(int i, int fifo_idx)
{
    return g_rx.speed[i] == g_speed &&
           g_rx.len[i] == g_fifo.len[fifo_idx] &&
           memcmp(g_rx.data[i], g_fifo.data[fifo_idx], g_fifo.len[fifo_idx]) == 0;
}

/* Number of PTT periods and the longest one, in blocks. */
static void ptt_periods(unsigned *count, size_t *longest)
{
    *count = 0;
    *longest = 0;
    size_t run_len = 0;
    for (size_t b = 0; b < g_nb; b++) {
        if (g_ptt[b]) {
            if (run_len == 0) {
                (*count)++;
            }
            run_len++;
            if (run_len > *longest) {
                *longest = run_len;
            }
        } else {
            run_len = 0;
        }
    }
}

static size_t zero_crossings(size_t from, size_t to)
{
    size_t z = 0;
    for (size_t i = from + 1; i < to; i++) {
        if ((g_out[i - 1] < 0) != (g_out[i] < 0)) {
            z++;
        }
    }
    return z;
}

/* ---- tests ---- */
static void test_idle_silence(void)
{
    setup(10, 255, 10, 2);
    run(100, false);
    bool any_ptt = false;
    for (size_t b = 0; b < g_nb; b++) {
        any_ptt |= g_ptt[b] || block_has_audio(b);
    }
    CHECK(!any_ptt);
    CHECK(!modem_tx_rx_muted(&g_tx));
}

static void loopback_one(modem_speed_t speed)
{
    setup_speed(speed, 10, 255, 10, 2);
    fifo_push(0, 60, 0x11);
    run_until_idle();
    decode_recording();
    CHECK_EQ_INT(g_rx.n, 1);
    CHECK(g_rx.n >= 1 && rx_matches(0, 0));
    modem_tx_stats_t s;
    modem_tx_get_stats(&g_tx, &s);
    CHECK_EQ_INT(s.frames_sent, 1);
    CHECK_EQ_INT(s.bursts, 1);
}

static void test_loopback_1200(void) { loopback_one(MODEM_SPEED_1200); }
static void test_loopback_300(void) { loopback_one(MODEM_SPEED_300); }

/* ---- chunked encoding must not change the audio ---- */
static void append_bits(uint8_t *dst, size_t *n, const uint8_t *src, size_t nbits)
{
    for (size_t i = 0; i < nbits; i++) {
        if (hdlc_bit_at(src, i)) {
            dst[*n >> 3] |= (uint8_t)(1u << (*n & 7));
        } else {
            dst[*n >> 3] &= (uint8_t)~(1u << (*n & 7));
        }
        (*n)++;
    }
}

static void stream_identical_one(modem_speed_t speed, size_t len, uint8_t txdelay, uint8_t txtail)
{
    static uint8_t ref_bits[1200];
    static uint8_t enc[800];
    static uint8_t flags[8];
    static int16_t ref[MAXS];
    memset(flags, 0x7E, sizeof flags);

    setup_speed(speed, txdelay, 255, 10, txtail);
    if (len == 338u) {
        g_fifo.port[0] = 0;
        g_fifo.len[0] = len;
        memset(g_fifo.data[0], 0xFF, len);
        g_fifo.n = 1;
    } else {
        fifo_push(0, len, 0x42);
    }
    run_until_idle();

    unsigned baud = speed == MODEM_SPEED_300 ? 300u : 1200u;
    unsigned lead = ((unsigned)txdelay * baud + 799u) / 800u;
    unsigned tail = ((unsigned)txtail * baud + 799u) / 800u;
    size_t nb = 0;
    for (unsigned i = 0; i < lead; i++) {
        append_bits(ref_bits, &nb, flags, 8);
    }
    size_t eb = hdlc_tx_encode(g_fifo.data[0], len, 1, 1, enc, sizeof enc * 8u);
    CHECK(eb > 0);
    append_bits(ref_bits, &nb, enc, eb);
    for (unsigned i = 0; i < tail; i++) {
        append_bits(ref_bits, &nb, flags, 8);
    }
    afsk_mod_t m;
    const afsk_mod_cfg_t cfg = speed == MODEM_SPEED_300 ? (afsk_mod_cfg_t)AFSK_MOD_CFG_300(FS)
                                                        : (afsk_mod_cfg_t)AFSK_MOD_CFG_DEFAULT(FS);
    afsk_mod_init(&m, &cfg);
    afsk_mod_start(&m, ref_bits, nb);
    size_t cnt = afsk_mod_fill(&m, ref, MAXS);
    CHECK(cnt > 0 && cnt < MAXS);
    CHECK(memcmp(g_out, ref, cnt * sizeof ref[0]) == 0);
    bool rest_silent = true;
    for (size_t i = cnt; i < g_nb * BLK; i++) {
        rest_silent &= g_out[i] == 0;
    }
    CHECK(rest_silent);
}

static void test_stream_samples_identical(void)
{
    stream_identical_one(MODEM_SPEED_1200, 338u, 30, 2);
    stream_identical_one(MODEM_SPEED_300, 200u, 30, 2);
}

/* A pop that wipes the slot: the frame must be fully encoded before the source is popped. */
static void wipe_pop(void *ctx)
{
    fifo_t *f = ctx;
    if (f->head < f->n) {
        memset(f->data[f->head], 0x55, KISS_MAX_DATA);
    }
    fifo_pop(ctx);
}

static void test_stream_pops_after_last_byte(void)
{
    static const modem_tx_src_t src = { fifo_peek, wipe_pop, &g_fifo };
    static uint8_t orig[KISS_MAX_DATA];
    setup(10, 255, 10, 2);
    modem_tx_init(&g_tx, FS, MODEM_SPEED_1200, &src, 777u);
    fifo_push(0, 338u, 0x33);
    memcpy(orig, g_fifo.data[0], 338u);
    run_until_idle();
    decode_recording();
    CHECK_EQ_INT(g_rx.n, 1);
    CHECK(g_rx.n >= 1 && g_rx.len[0] == 338u && memcmp(g_rx.data[0], orig, 338u) == 0);
}

static void test_loopback_burst(void)
{
    setup(10, 255, 10, 2);
    fifo_push(0, 20, 0x21);
    fifo_push(0, 100, 0x22);
    fifo_push(0, 338, 0x23);
    run_until_idle();
    decode_recording();
    CHECK_EQ_INT(g_rx.n, 3);
    for (int i = 0; i < 3 && i < g_rx.n; i++) {
        CHECK(rx_matches(i, i));
    }
    unsigned periods;
    size_t longest;
    ptt_periods(&periods, &longest);
    CHECK_EQ_INT(periods, 1);
}

static void test_burst_budget(void)
{
    setup_speed(MODEM_SPEED_300, 50, 255, 10, 2);
    for (int i = 0; i < 4; i++) {
        fifo_push(0, 338, (uint8_t)(0x41 + i));
    }
    run_until_idle();
    unsigned periods;
    size_t longest;
    ptt_periods(&periods, &longest);
    CHECK(longest <= 18000u + 2u);
    CHECK(periods >= 2u);
    modem_tx_stats_t s;
    modem_tx_get_stats(&g_tx, &s);
    CHECK_EQ_INT(s.frames_sent, 4);
    CHECK_EQ_INT(s.timeouts, 0);
    decode_recording();
    CHECK_EQ_INT(g_rx.n, 4);
}

static void test_longest_frame_no_timeout(void)
{
    setup_speed(MODEM_SPEED_300, 255, 255, 10, 255);
    fifo_push(0, 338, 0x51);
    run_until_idle();
    modem_tx_stats_t s;
    modem_tx_get_stats(&g_tx, &s);
    CHECK_EQ_INT(s.frames_sent, 1);
    CHECK_EQ_INT(s.timeouts, 0);
    decode_recording();
    CHECK_EQ_INT(g_rx.n, 1);
}

static void test_txdelay_and_length(void)
{
    static uint8_t bits[(HDLC_TX_MAX_BITS(KISS_MAX_DATA, 1u, 1u) + 7u) / 8u];
    setup(30, 255, 10, 5);
    fifo_push(0, 60, 0x61);
    size_t frame_bits = hdlc_tx_encode(g_fifo.data[0], 60, 1, 1, bits, sizeof bits * 8u);
    run_until_idle();
    size_t lead = (30u * 1200u + 799u) / 800u; /* 45 flags */
    size_t tail = (5u * 1200u + 799u) / 800u;  /* 8 flags */
    size_t samples = (lead * 8u + frame_bits + tail * 8u) * 40u;
    size_t audio_blocks = (samples + BLK - 1u) / BLK;
    size_t on = 0;
    for (size_t b = 0; b < g_nb; b++) {
        on += g_ptt[b] ? 1u : 0u;
    }
    /* audio blocks + the half still playing + the hang time */
    CHECK(on >= audio_blocks + 1u + MODEM_TX_PTT_HANG_MS &&
          on <= audio_blocks + 2u + MODEM_TX_PTT_HANG_MS);
}

static void test_ptt_release_after_audio(void)
{
    setup(10, 255, 10, 2);
    fifo_push(0, 60, 0x71);
    run_until_idle();
    size_t first = MAXB, last = 0;
    for (size_t b = 0; b < g_nb; b++) {
        if (block_has_audio(b)) {
            if (first == MAXB) {
                first = b;
            }
            last = b;
        }
    }
    CHECK(first < MAXB);
    CHECK(g_ptt[first]);
    CHECK(first == 0 || !g_ptt[first - 1]);
    CHECK(g_ptt[last]);
    /* PTT stays on for the half still playing and MODEM_TX_PTT_HANG_MS more (radio latency). */
    const size_t hang = MODEM_TX_PTT_HANG_MS; /* 1 ms blocks */
    for (size_t b = last + 1u; b <= last + 1u + hang; b++) {
        CHECK(g_ptt[b]);
        CHECK(!block_has_audio(b));
    }
    CHECK(!g_ptt[last + 2u + hang]);
}

static void test_waits_for_dcd(void)
{
    setup(10, 255, 10, 2);
    fifo_push(0, 60, 0x81);
    run(200, true);
    for (size_t b = 0; b < g_nb; b++) {
        CHECK(!g_ptt[b]);
    }
    CHECK(step(false));
}

static void test_mute_window(void)
{
    setup(10, 255, 10, 2);
    fifo_push(0, 30, 0x91);
    size_t rel = 0;
    bool was = false;
    while (g_nb < MAXB) {
        bool ptt = step(false);
        if (ptt) {
            CHECK(modem_tx_rx_muted(&g_tx));
        }
        if (was && !ptt) {
            rel = g_nb - 1u; /* the release block */
            break;
        }
        was = ptt;
    }
    CHECK(rel > 0);
    for (unsigned i = 1; i < 100u; i++) {
        step(false);
        if (i == 99u) {
            CHECK(modem_tx_rx_muted(&g_tx));
        }
    }
    step(false);
    CHECK(!modem_tx_rx_muted(&g_tx));
}

/* The receive mute counts as a busy channel: no key within 100 ms of our release, even while
 * the real DCD (a station we could not hear while keyed) is on. */
static void test_mute_counts_as_busy(void)
{
    setup(10, 255, 10, 2);
    fifo_push(0, 30, 0xA1);
    size_t rel = 0, second_key = 0;
    bool keyed_once = false, was = false;
    while (g_nb < 20000u && second_key == 0) {
        bool dcd = keyed_once && (rel == 0 || g_nb < rel + 50u);
        bool ptt = step(dcd);
        if (ptt && !was) {
            if (keyed_once) {
                second_key = g_nb - 1u;
            }
            keyed_once = true;
        }
        if (was && !ptt && rel == 0) {
            rel = g_nb - 1u;
            fifo_push(0, 30, 0xA2); /* arrives right after release */
        }
        was = ptt;
    }
    CHECK(rel > 0);
    CHECK(second_key >= rel + 100u);
}

static void test_timeout_releases(void)
{
    setup(10, 255, 10, 2);
    modem_tx_tone(&g_tx, 0, MODEM_TX_TONE_MARK);
    size_t off = 0;
    for (size_t b = 0; b < 21000u; b++) {
        if (b == 10000u) {
            modem_tx_tone(&g_tx, 0, MODEM_TX_TONE_MARK);
        }
        bool ptt = step(false);
        if (!ptt && off == 0 && b > 0) {
            off = b;
        }
    }
    CHECK(off >= 20000u && off <= 20002u);
    modem_tx_stats_t s;
    modem_tx_get_stats(&g_tx, &s);
    CHECK_EQ_INT(s.timeouts, 1);
    CHECK(modem_tx_take_timeout(&g_tx));
    CHECK(!modem_tx_take_timeout(&g_tx));
}

static void tone_freq_check(modem_speed_t speed, uint8_t mode, size_t expect_zc)
{
    setup_speed(speed, 10, 255, 10, 2);
    modem_tx_tone(&g_tx, 0, mode);
    run(2000, false);
    size_t z = zero_crossings(24000u, 72000u); /* 1 s */
    CHECK(z * 100u >= expect_zc * 98u && z * 100u <= expect_zc * 102u);
}

static void test_tone_modes(void)
{
    tone_freq_check(MODEM_SPEED_1200, MODEM_TX_TONE_MARK, 2400u);
    tone_freq_check(MODEM_SPEED_1200, MODEM_TX_TONE_SPACE, 4400u);
    tone_freq_check(MODEM_SPEED_300, MODEM_TX_TONE_MARK, 3200u);
    tone_freq_check(MODEM_SPEED_300, MODEM_TX_TONE_SPACE, 3600u);
    /* alternating: tone changes every bit, between mark and space */
    setup(10, 255, 10, 2);
    modem_tx_tone(&g_tx, 0, MODEM_TX_TONE_ALT);
    run(2000, false);
    size_t z = zero_crossings(24000u, 72000u);
    CHECK(z > 2400u + 200u && z < 4400u - 200u);
}

static void test_tone_auto_stop(void)
{
    setup(10, 255, 10, 2);
    modem_tx_tone(&g_tx, 0, MODEM_TX_TONE_MARK);
    run(15100, false);
    CHECK(g_ptt[0]);
    CHECK(g_ptt[14999]);
    CHECK(g_ptt[15000 + MODEM_TX_PTT_HANG_MS]);
    CHECK(!g_ptt[15001 + MODEM_TX_PTT_HANG_MS]);
    CHECK(block_has_audio(14999));
    CHECK(!block_has_audio(15000));
    modem_tx_stats_t s;
    modem_tx_get_stats(&g_tx, &s);
    CHECK_EQ_INT(s.tones, 1);
    CHECK_EQ_INT(s.timeouts, 0);
}

static void test_tone_stop_cmd(void)
{
    setup_speed(MODEM_SPEED_300, 10, 255, 10, 2);
    modem_tx_tone(&g_tx, 0, MODEM_TX_TONE_SPACE);
    run(1000, false);
    CHECK(g_ptt[999]);
    modem_tx_tone(&g_tx, 0, MODEM_TX_TONE_STOP);
    run(5 + MODEM_TX_PTT_HANG_MS, false);
    CHECK(!g_ptt[g_nb - 1u]);
    CHECK(!block_has_audio(g_nb - 1u));
}

static void test_tone_ignored_during_frame(void)
{
    setup(10, 255, 10, 2);
    fifo_push(0, 60, 0xB1);
    run(10, false);
    CHECK(g_ptt[9]);
    modem_tx_tone(&g_tx, 0, MODEM_TX_TONE_MARK);
    run_until_idle();
    modem_tx_stats_t s;
    modem_tx_get_stats(&g_tx, &s);
    CHECK_EQ_INT(s.tones_ignored, 1);
    CHECK_EQ_INT(s.tones, 0);
    decode_recording();
    CHECK_EQ_INT(g_rx.n, 1);
}

static void test_tone_during_access(void)
{
    setup(10, 255, 10, 2);
    fifo_push(0, 60, 0xC1);
    run(20, true); /* waiting in CSMA */
    CHECK(!g_ptt[19]);
    modem_tx_tone(&g_tx, 0, MODEM_TX_TONE_MARK);
    run(100, true);
    CHECK(g_ptt[g_nb - 1u]);
    modem_tx_stats_t s;
    modem_tx_get_stats(&g_tx, &s);
    CHECK_EQ_INT(s.frames_sent, 0);
    modem_tx_tone(&g_tx, 0, MODEM_TX_TONE_STOP);
    /* The tone ends; the waiting frame goes through channel access again once the channel is
     * clear and the 100 ms mute window is over. */
    size_t rel = 0, key2 = 0;
    bool was = true;
    for (int i = 0; i < 300 && key2 == 0; i++) {
        bool ptt = step(false);
        if (was && !ptt) {
            rel = g_nb - 1u;
        }
        if (!was && ptt) {
            key2 = g_nb - 1u;
        }
        was = ptt;
    }
    CHECK(rel > 0 && key2 >= rel + 100u);
    run_until_idle();
    modem_tx_get_stats(&g_tx, &s);
    CHECK_EQ_INT(s.frames_sent, 1);
    CHECK_EQ_INT(s.tones, 1);
}

static void test_csma_deferrals_exported(void)
{
    setup(10, 0, 1, 2); /* p = 1/256, one slot = 10 blocks */
    fifo_push(0, 30, 0xD1);
    run(200, false);
    modem_tx_stats_t s;
    modem_tx_get_stats(&g_tx, &s);
    CHECK(s.csma_deferrals > 0u);
    CHECK_EQ_INT(s.csma_deferrals, g_tx.csma.deferrals);
}

/* After a PTT timeout a tone command does not re-key: it is ignored and counted. */
static void test_tone_ignored_after_timeout(void)
{
    setup(10, 255, 10, 2);
    modem_tx_tone(&g_tx, 0, MODEM_TX_TONE_MARK);
    bool timed_out = false;
    for (size_t b = 0; b < 21000u && !timed_out; b++) {
        if (b == 10000u) {
            modem_tx_tone(&g_tx, 0, MODEM_TX_TONE_MARK);
        }
        step(false);
        timed_out = modem_tx_take_timeout(&g_tx);
    }
    CHECK(timed_out);
    modem_tx_tone(&g_tx, 0, MODEM_TX_TONE_MARK);
    CHECK(!step(false));
    modem_tx_stats_t s;
    modem_tx_get_stats(&g_tx, &s);
    CHECK_EQ_INT(s.tones, 2);
    CHECK_EQ_INT(s.tones_ignored, 1);
}

/* Peak |sample| of a tone on port 0 between samples 24000 and 72000, after set_output. */
static int tone_peak(uint8_t mode, bool set, uint8_t gain, uint8_t twist)
{
    setup(10, 255, 10, 2);
    if (set) {
        modem_tx_set_output(&g_tx, gain, twist);
    }
    modem_tx_tone(&g_tx, 0, mode);
    run(2000, false);
    int peak = 0;
    for (size_t i = 24000u; i < 72000u; i++) {
        int v = g_out[i] < 0 ? -g_out[i] : g_out[i];
        if (v > peak) {
            peak = v;
        }
    }
    return peak;
}

static void test_output_default_unchanged(void)
{
    static int16_t ref[96000];
    setup(10, 255, 10, 2);
    modem_tx_tone(&g_tx, 0, MODEM_TX_TONE_ALT);
    run(2000, false);
    memcpy(ref, g_out, sizeof ref);
    setup(10, 255, 10, 2);
    modem_tx_set_output(&g_tx, 255u, 50u);
    modem_tx_tone(&g_tx, 0, MODEM_TX_TONE_ALT);
    run(2000, false);
    CHECK(memcmp(ref, g_out, sizeof ref) == 0);
}

static void test_output_gain(void)
{
    int full = tone_peak(MODEM_TX_TONE_MARK, false, 0, 0);
    int low = tone_peak(MODEM_TX_TONE_MARK, true, 235u, 50u);
    double r = (double)low / (double)full;
    printf("  gain 235: %.4f\n", r);
    CHECK(r > 0.794 * 0.99 && r < 0.794 * 1.01);
    int zero = tone_peak(MODEM_TX_TONE_SPACE, true, 0u, 50u);
    r = (double)zero / (double)full;
    CHECK(r > 0.0531 * 0.98 && r < 0.0531 * 1.02); /* -25.5 dB */
}

static void test_output_twist(void)
{
    int full = tone_peak(MODEM_TX_TONE_MARK, false, 0, 0);
    int m = tone_peak(MODEM_TX_TONE_MARK, true, 255u, 75u);
    int s = tone_peak(MODEM_TX_TONE_SPACE, true, 255u, 75u);
    CHECK(abs(m * 2 - full) <= full / 100);
    CHECK(abs(s - full) <= full / 100);
    s = tone_peak(MODEM_TX_TONE_SPACE, true, 255u, 0u);
    CHECK(s == 0);
    m = tone_peak(MODEM_TX_TONE_MARK, true, 255u, 25u);
    CHECK(abs(m - full) <= full / 100);
}

static void test_output_phase_continuous(void)
{
    static int16_t ref[96000];
    setup(10, 255, 10, 2);
    modem_tx_tone(&g_tx, 0, MODEM_TX_TONE_MARK);
    run(2000, false);
    memcpy(ref, g_out, sizeof ref);
    setup(10, 255, 10, 2);
    modem_tx_tone(&g_tx, 0, MODEM_TX_TONE_MARK);
    run(1000, false);
    modem_tx_set_output(&g_tx, 200u, 50u);
    run(1000, false);
    /* the phase goes on: from the first changed sample on, the output is the unchanged run
     * scaled by the gain (a phase or bit-clock restart would not match) */
    double r = pow(10.0, -55.0 * 0.005);
    size_t k = 0;
    while (k < 96000u && g_out[k] == ref[k]) {
        k++;
    }
    CHECK(k >= 48000u && k < 50000u);
    int maxe = 0;
    for (size_t i = k; i < 96000u; i++) {
        int e = abs(g_out[i] - (int)lround(r * ref[i]));
        if (e > maxe) {
            maxe = e;
        }
    }
    printf("  change at %zu, max error %d\n", k, maxe);
    CHECK(maxe <= 3);
}

/* ---- silent test transmission and hold ---- */
static uint8_t g_tf[338];

static bool any_ptt(void)
{
    for (size_t b = 0; b < g_nb; b++) {
        if (g_ptt[b]) {
            return true;
        }
    }
    return false;
}

static bool rx_is_test_frame(int i, modem_speed_t speed)
{
    return g_rx.speed[i] == speed && g_rx.len[i] == sizeof g_tf &&
           memcmp(g_rx.data[i], g_tf, sizeof g_tf) == 0;
}

static void test_tx_no_ptt_one(modem_speed_t speed)
{
    setup_speed(speed, 10, 255, 10, 2);
    sim_random_frame(g_tf, sizeof g_tf);
    CHECK(modem_tx_test_start(&g_tx, 0, g_tf, sizeof g_tf, &g_par[0]));
    CHECK(modem_tx_test_busy(&g_tx));
    CHECK(!modem_tx_idle(&g_tx));
    size_t flip = 0;
    while (g_nb < MAXB && modem_tx_test_busy(&g_tx)) {
        CHECK(!step(false));
        CHECK(!modem_tx_rx_muted(&g_tx));
        flip = g_nb - 1u;
    }
    CHECK(!modem_tx_test_busy(&g_tx));
    CHECK(block_has_audio(flip)); /* the block of the last sample */
    run(10, false);
    for (size_t b = flip + 1u; b < g_nb; b++) {
        CHECK(!block_has_audio(b));
    }
    CHECK(!any_ptt());
    CHECK(!modem_tx_rx_muted(&g_tx));
    CHECK(modem_tx_idle(&g_tx));
    decode_recording();
    CHECK_EQ_INT(g_rx.n, 1);
    CHECK(g_rx.n >= 1 && rx_is_test_frame(0, speed));
    modem_tx_stats_t s;
    modem_tx_get_stats(&g_tx, &s);
    CHECK_EQ_INT(s.frames_sent, 0);
    CHECK_EQ_INT(s.bursts, 0);
}

static void test_test_tx_no_ptt(void)
{
    test_tx_no_ptt_one(MODEM_SPEED_1200);
    test_tx_no_ptt_one(MODEM_SPEED_300);
}

static void test_test_tx_rejected_when_busy(void)
{
    setup(10, 255, 10, 2);
    g_par[0].full_duplex = 1;
    sim_random_frame(g_tf, sizeof g_tf);
    fifo_push(0, 60, 0x71);
    CHECK(!modem_tx_idle(&g_tx)); /* a frame is queued */
    run(5, false);
    CHECK(g_ptt[g_nb - 1u]);
    CHECK(!modem_tx_test_start(&g_tx, 0, g_tf, sizeof g_tf, &g_par[0]));
    CHECK(!modem_tx_test_busy(&g_tx));
    CHECK(!modem_tx_idle(&g_tx));
    run_until_idle();
    CHECK(modem_tx_idle(&g_tx));
    decode_recording();
    CHECK_EQ_INT(g_rx.n, 1);
}

static void test_test_tx_ignores_queue(void)
{
    setup(10, 255, 10, 2);
    sim_random_frame(g_tf, sizeof g_tf);
    CHECK(modem_tx_test_start(&g_tx, 0, g_tf, sizeof g_tf, &g_par[0]));
    run(5, false);
    fifo_push(0, 60, 0x72);
    while (g_nb < MAXB && modem_tx_test_busy(&g_tx)) {
        step(false);
    }
    CHECK(!any_ptt());
    CHECK_EQ_INT(g_fifo.head, 0);
    decode_recording();
    CHECK_EQ_INT(g_rx.n, 1);
    CHECK(g_rx.n >= 1 && rx_is_test_frame(0, 0));
    /* the queued frame goes out afterwards, with PTT */
    run_until_idle();
    CHECK(any_ptt());
    CHECK_EQ_INT(g_fifo.head, 1);
}

static void test_hold_keeps_queue(void)
{
    setup(10, 255, 10, 2);
    modem_tx_hold(&g_tx, true);
    fifo_push(0, 60, 0x73);
    run(500, false);
    CHECK(!any_ptt());
    CHECK_EQ_INT(g_fifo.head, 0);
    CHECK(!modem_tx_idle(&g_tx));
    modem_tx_hold(&g_tx, false);
    run_until_idle();
    CHECK(any_ptt());
    CHECK_EQ_INT(g_fifo.head, 1);
    decode_recording();
    CHECK_EQ_INT(g_rx.n, 1);
}

static void test_hold_ignores_tone(void)
{
    setup(10, 255, 10, 2);
    modem_tx_hold(&g_tx, true);
    modem_tx_tone(&g_tx, 0, MODEM_TX_TONE_MARK);
    run(20, false);
    CHECK(!any_ptt());
    modem_tx_stats_t s;
    modem_tx_get_stats(&g_tx, &s);
    CHECK_EQ_INT(s.tones_ignored, 1);
    CHECK_EQ_INT(s.tones, 0);
}

static void test_tx_set_speed_idle_and_busy(void)
{
    setup_speed(MODEM_SPEED_1200, 10, 255, 10, 2);
    CHECK_EQ_INT(modem_tx_speed(&g_tx), MODEM_SPEED_1200);
    modem_tx_set_output(&g_tx, 200u, 30u);
    const float want_mark = g_tx.mod.afsk.amp_mark;
    const float want_space = g_tx.mod.afsk.amp_space;

    /* Busy while transmitting: speed switch refused. */
    fifo_push(0, 60, 0xE1);
    run(5, false);
    CHECK(g_ptt[g_nb - 1u]);
    CHECK(!modem_tx_set_speed(&g_tx, MODEM_SPEED_300));
    CHECK_EQ_INT(modem_tx_speed(&g_tx), MODEM_SPEED_1200);
    run_until_idle();
    CHECK(modem_tx_idle(&g_tx));

    /* Idle: speed switch succeeds and preserves output gain & twist. */
    CHECK(modem_tx_set_speed(&g_tx, MODEM_SPEED_300));
    CHECK_EQ_INT(modem_tx_speed(&g_tx), MODEM_SPEED_300);
    CHECK(g_tx.mod.afsk.amp_mark == want_mark);
    CHECK(g_tx.mod.afsk.amp_space == want_space);

    /* Transmit a 300-baud frame and verify modem_rx decodes it at 300 baud. */
    g_nb = 0;
    g_speed = MODEM_SPEED_300;
    memset(&g_fifo, 0, sizeof g_fifo);
    fifo_push(0, 60, 0xE2);
    run_until_idle();
    decode_recording();
    CHECK_EQ_INT(g_rx.n, 1);
    CHECK(g_rx.n >= 1 && rx_matches(0, 0));
}

static void test_fx25_loopback_all_speeds_and_fallback(void)
{
    static const modem_speed_t speeds[] = { MODEM_SPEED_1200, MODEM_SPEED_300, MODEM_SPEED_9600 };
    for (size_t s = 0; s < sizeof(speeds) / sizeof(speeds[0]); s++) {
        setup_speed(speeds[s], 10, 255, 10, 2);
        modem_tx_set_fx25(&g_tx, FX25_MODE_AUTO);
        fifo_push(0, 48, (uint8_t)(0xF0 + s));
        run_until_idle();
        modem_tx_stats_t st;
        modem_tx_get_stats(&g_tx, &st);
        CHECK_EQ_INT(st.fx25_sent, 1);
        CHECK_EQ_INT(st.fx25_fallback, 0);
        decode_recording();
        CHECK_EQ_INT(g_rx.n, 1);
        CHECK(g_rx.n >= 1 && rx_matches(0, 0));
    }

    /* Oversized frame (320 B) must fall back to plain AX.25 and still decode cleanly. */
    setup_speed(MODEM_SPEED_1200, 10, 255, 10, 2);
    modem_tx_set_fx25(&g_tx, FX25_MODE_AUTO);
    fifo_push(0, 320, 0xFA);
    run_until_idle();
    modem_tx_stats_t st;
    modem_tx_get_stats(&g_tx, &st);
    CHECK_EQ_INT(st.fx25_sent, 0);
    CHECK_EQ_INT(st.fx25_fallback, 1);
    decode_recording();
    CHECK_EQ_INT(g_rx.n, 1);
    CHECK(g_rx.n >= 1 && rx_matches(0, 0));

    /* OFF mode sends plain AX.25 (fx25_sent == 0, fx25_fallback == 0). */
    setup_speed(MODEM_SPEED_1200, 10, 255, 10, 2);
    modem_tx_set_fx25(&g_tx, FX25_MODE_OFF);
    fifo_push(0, 48, 0xFB);
    run_until_idle();
    modem_tx_get_stats(&g_tx, &st);
    CHECK_EQ_INT(st.fx25_sent, 0);
    CHECK_EQ_INT(st.fx25_fallback, 0);
    decode_recording();
    CHECK_EQ_INT(g_rx.n, 1);
    CHECK(g_rx.n >= 1 && rx_matches(0, 0));
}

int main(void)
{
    test_tx_set_speed_idle_and_busy();
    test_fx25_loopback_all_speeds_and_fallback();
    test_test_tx_no_ptt();
    test_test_tx_rejected_when_busy();
    test_test_tx_ignores_queue();
    test_hold_keeps_queue();
    test_hold_ignores_tone();
    test_output_default_unchanged();
    test_output_gain();
    test_output_twist();
    test_output_phase_continuous();
    test_idle_silence();
    test_loopback_1200();
    test_loopback_300();
    test_stream_samples_identical();
    test_stream_pops_after_last_byte();
    test_loopback_burst();
    test_burst_budget();
    test_longest_frame_no_timeout();
    test_txdelay_and_length();
    test_ptt_release_after_audio();
    test_waits_for_dcd();
    test_mute_window();
    test_mute_counts_as_busy();
    test_timeout_releases();
    test_tone_modes();
    test_tone_auto_stop();
    test_tone_stop_cmd();
    test_tone_ignored_during_frame();
    test_tone_during_access();
    test_csma_deferrals_exported();
    test_tone_ignored_after_timeout();
    return test_summary("test_modem_tx");
}
