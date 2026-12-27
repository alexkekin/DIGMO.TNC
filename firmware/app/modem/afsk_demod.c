#include "afsk_demod.h"

#include "afsk_sine.h"

#include <math.h>
#include <string.h>

/* Step 1: single-pole high-pass y = x - x1 + pole * y1, pole = exp(-2 pi fc / fs); the corner
 * is cfg->hpf_corner_hz (the numbers below are for the 1200 value, 900 Hz).
 * Spec: DC blocker at ~10-20 Hz; the first version used pole 0.996 (~30 Hz). On the
 * WA8LMF track 2 (de-emphasized speaker audio) that gave 650 frames vs 982 for Dire
 * Wolf atest -P A: the one-bit boxcar correlators have high sidelobes, and the strong
 * low-frequency content of de-emphasized audio leaked into the 1200 Hz correlator.
 * Raising the corner turns the stage into a mild pre-emphasis that removes it.
 * Corner sweep, frames on track 1 / track 2 (atest -P A: 1005 / 982):
 *   30 Hz 957/650, 600 Hz 952/755, 750 Hz 951/866, 850 Hz 955/910, 900 Hz 955/920,
 *   1000 Hz 952/922, 1100 Hz 948/927, 1300 Hz 944/936.
 * AGC, PLL inertia and DCD constants moved track 2 by at most +6 frames.
 * Cost on synthetic white Gaussian noise (48 kHz, amplitude 16000): frames decoded
 * drop at sigma >= 10000 (sigma 10000: 180 -> 154 of 186, 12000: 111 -> 65), and DCD
 * locks later (see step 9). Real receiver audio, not white noise, decides here.
 *
 * Experiment 2026-12-03 (branch exp/rx1200-bpf, not merged; spec
 * docs/superpowers/specs/2026-12-03-rx1200-input-bpf-design.md): a linear-phase band-pass
 * FIR (Hamming-windowed sinc, float, 48 kHz) in front of this demod, 1200 path only, with
 * the high-pass at 900 Hz ("hpf 900") or lowered to a 30 Hz DC blocker ("hpf 30").
 * WA8LMF track 1 / track 2 (wav_decode, 3 slicers; Dire Wolf -P A 1005 / 982):
 *   no FIR, hpf 900 (current)  973 / 937      no FIR, hpf 30         977 / 663
 *   taps  band       hpf 900    hpf 30
 *    81   800-2600   980/926    992/919
 *    81   900-2500   970/926    985/914
 *    81  1000-2400   954/923    970/906
 *   121   800-2600      -       996/934
 *   161   700-2700   990/948    994/945
 *   161   800-2600   992/941    999/948   <- best
 *   161   900-2500   984/947    996/947
 *   161  1000-2400   957/937    978/941
 *   241   800-2600   992/943    998/939
 *   241   900-2500      -      1006/930
 *   321   800-2600   987/951    994/928
 *   321   900-2500   990/942   1004/919
 *   321  1000-2400   980/945    994/939
 * White noise through modem_rx (exp_noise: 200 UI frames 20-120 B, amplitude 16000;
 * these numbers are not comparable with the 186-frame figures above), good frames at sigma
 * 12000 / 14000 / 16000: current 145/33/3; 161 800-2600 hpf 30: 198/174/93; 161 900-2500
 * hpf 30: 195/170/90; 161 900-2500 hpf 900: 197/150/62; 321 800-2600 hpf 900: 196/162/75.
 * All 200/200 at sigma <= 10000. DCD lock, flags mean (max) at sigma 3000 / 7000 / 10000:
 * current 6.7 (8) / 7.2 (13) / 10.3 (24); 161 800-2600 hpf 30: 7.2 (8) / 7.3 (11) / 8.3 (19).
 * False DCD in 500 s of noise (sigma 1000/3000/7000/12000): 0 for both. bench300: 300-baud
 * counts identical on all 17 files; one 18-byte malformed 1200 frame with a good FCS appears
 * on sim_s32000_f25 (noise CRC collision). Cost of 161 taps at 48 kHz: ~7.7 M MAC/s (half the
 * multiplies with the symmetric form), ~1.3 KB RAM in float.
 * Caveats (branch review): the "best" was picked on the same two tracks, and neighbours
 * scatter by +-10-20 frames with no trend, so the honest reading is "161-321 taps with
 * lo <= 900 Hz: about +15-30 on track 1, level to +14 on track 2", not a sharp optimum. The
 * tracks are 44.1 kHz: 161 taps there match ~175 taps at 48 kHz (same transition width,
 * ~3.3 fs/N, i.e. ~1 kHz, so 1200/2200 Hz lie in the transition band). "hpf 30" also removes
 * the ~1.3 dB tone tilt of the 900 Hz high-pass, which is part of its gain. Full-band white
 * noise flatters any band-pass; radio speaker audio is already band-limited.
 *
 * Implemented 2026-12-03 (spec docs/superpowers/specs/2026-12-03-rx1200-bpf-design.md): modem_rx
 * runs a bpf_fir band-pass in front of this demod (MODEM_RX_BPF_*, length in bits) and sets this
 * high-pass to MODEM_RX_1200_HPF_HZ; AFSK_DEMOD_CFG_1200 keeps 900 Hz for use without it.
 * Tuning on tracks 1 / 2 only (tools/bench/tune_bpf.sh, firmware code; tracks 3 / 4 held out),
 * track 1 / track 2, bits x band x hpf:
 *   bits  band       hpf 30     hpf 900
 *   3.5   700-2700   996/941    988/941
 *   3.5   800-2600   995/942    989/933
 *   3.5   900-2500   994/935    976/932
 *   4.4   700-2700   994/945    990/948
 *   4.4   800-2600   999/948    992/941
 *   4.4   900-2500   996/947    984/947
 *   5     700-2700   995/943    990/950
 *   5     800-2600   999/949    991/942   <- chosen
 *   5     900-2500   998/949    986/951
 *   6     700-2700   994/938    989/950
 *   6     800-2600   999/944    990/945
 *   6     900-2500  1004/937    987/951
 * Top 5 by sum (all hpf 30) checked with noise1200, bench300 and the ctest tests: both 900-2500
 * variants fail test_twist_helps_weak_space (space -9 dB: twist +6 no longer beats -3, e.g.
 * 36 vs 41 frames at 5 bits), so they are out. Survivors (noise1200 good frames at sigma
 * 12000 / 14000 / 16000; all have false DCD 0, bench300 300-baud counts equal to main, no 1200
 * frames there): 5 bits 800-2600 198/174/96, 4.4 bits 198/175/93, 6 bits 198/169/95; all within
 * 5 frames on the tracks, so the noise sum decides: 5 bits (201 taps at 48 kHz, 183 at 44.1).
 * DCD lock (flags mean at sigma 3000/7000/10000): 7.1/7.4/8.4 (without the band-pass
 * 6.7/7.2/10.3). With hpf 900 the weak-space test is fine but tracks and noise are lower
 * (4.4 bits: 992/941, noise 198/166/82). Frozen before tracks 3 / 4 were decoded with the filter.
 * Held-out check after the freeze (bench.sh; before the band-pass -> with it; Dire Wolf -P A):
 * track 3 (100 Mic-E bursts) 100 -> 100 (100), track 4 (drive test) 95 -> 99 (101). Passed. */

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

/* Step 5: per-tone peak/valley AGC (Dire Wolf values at 44.1 kHz). */
#define AGC_ATTACK 0.70f
#define AGC_DECAY 0.00009f
#define AGC_MIN_SPAN 1e-6f

/* Step 6: several slicers (variant C, modem_rx MODEM_RX_1200_N / MODEM_RX_1200_GAINS). Each
 * scales the space amplitude above its floor by a gain (twist). Good 1200 frames decoded by
 * wav_decode on WA8LMF track 1 / track 2 (2026-12-02; Dire Wolf 1.7 -P A 1005 / 982,
 * -P A+ 1014 / 1000; gains in dB, slicer 0 always 0 dB):
 *   N=1                         955 / 920
 *   N=2  +2 / -2                970 / 931,  958 / 928
 *   N=3  +-1 / +-1.5 / +-2      962 / 935,  966 / 938,  973 / 937   <- chosen: +-2 dB
 *   N=3  +-2.5 / +-3 / +-4.5    969 / 937,  969 / 934,  961 / 929
 *   N=3  +-6                    958 / 923
 *   N=3  asymmetric -1/+3, -2/+3, +2/+4, -1.5/+2.5: 973/932, 972/932, 972/932, 970/936
 *   N=4  -2/+2/+4               975 / 938
 *   N=5  +-1,+-2 / +-2,+-4 / +-1.5,+-3 / +-3,+-6: 974/938, 975/939, 975/940, 969/934
 * N=5 adds 2-3 frames for ~840 bytes more; N=3 at +-2 dB kept. No 300-baud frames on the
 * tracks in any run. False DCD in 500 s of white noise at sigma 1000/3000/7000/12000 is the
 * same with N=3 as with N=1 (throwaway harness through modem_rx). A threshold offset instead
 * of a gain was not tried: the gain met the target (track 2 >= 933). */

/* Step 7: DPLL inertia applied on each tone transition (Dire Wolf). */
#define PLL_INERTIA_LOCKED 0.74f
#define PLL_INERTIA_SEARCH 0.50f

/* Step 9: DCD. A tone transition is good when it falls near the expected bit edge
 * (DPLL counter near 0), bad otherwise. Final values, tuned with test_afsk_demod
 * (1 bit = 2^32 counter units):
 *
 * - Window +-3/16 bit (3 * 2^28), not the +-1/8 (2^29) of the spec / Dire Wolf.
 *   The one-bit boxcar correlators leak the other tone over a partial window, and
 *   with continuous-phase FSK that leakage depends on the tone phase at the edge:
 *   even on a clean signal some flag edges land at +-0.12 bit, right on the 1/8
 *   limit, so with noise sigma 3000 half the preamble edges counted as bad and DCD
 *   took 35-39 flags (test limit 20). At +-3/16: 5.6 flags (sigma 3000), 10.8 flags
 *   (sigma 7000); +-5/32 gave 10.8 / 36.6 flags. (First measured with an 8-bit score
 *   window and on >= 30; the numbers in the last paragraph are for the final scheme.)
 *
 * - Good/bad is tallied per recovered bit as in Dire Wolf 1.6+ rather than over a
 *   history of the last 32 transitions (spec wording). Per transition, noise still
 *   scored ~33% good (chatter right after the DPLL is pulled to 0), and no on/off
 *   pair separated it from a noisy preamble: on >= 20 gave 766 false DCD events in
 *   120 s of noise, on >= 26 still 13 while needing 37 flags to lock. Per bit: a
 *   score bit is "good - bad transitions over a window of the last bits >=
 *   DCD_SCORE_MIN" (2), 32 score bits in the history.
 *
 * - Two windows. DCD turns on when 32 of 32 score bits computed over the last 8 bits
 *   are set (a flag has 2 transitions per 8 bits); it turns off when <= 6 of 32 score
 *   bits computed over the last 12 bits are set. Max-stuffed data (all-0xFF info)
 *   has one transition per 6 bits, so an 8-bit window dropped DCD inside such frames
 *   at sigma 3000; the 12-bit window always holds 2 of them. Using 12 bits also for
 *   turn-on made noise score too often (sigma 1000/3000/7000: 10/6/11 false events
 *   in 500 s with min 2, 34 flags to lock with min 3), and on >= 30 with 8-bit
 *   windows gave 0/1/1.
 *
 * - Final measurement (throwaway harness, Gaussian noise at 48 kHz, 500 s, two seed
 *   sets): false DCD-on events 0 / 0 / 0 at sigma 1000 / 3000 / 7000. Flags to DCD
 *   on (amplitude 16000, 40 seeds): sigma 3000 mean 6.0 max 6; sigma 7000 mean 10.3
 *   max 26. Off ~33 ms after the signal ends. These were measured with the input
 *   high-pass at 30 Hz. With the final 900 Hz corner (step 1, same harness, 40 flags
 *   of preamble): sigma 3000 mean 8.0 max 33; sigma 7000 mean 15.1, 7 of 40 seeds
 *   not locked within 40 flags; false DCD-on events still 0 / 0 / 0. */
#define DCD_GOOD_WIDTH ((int32_t)(3u << 28))
#define DCD_SCORE_MIN 2
#define DCD_ON 32
#define DCD_OFF 6

void afsk_slicer_init(afsk_slicer_t *s, float fs, float baud, afsk_bit_cb cb, void *ctx)
{
    memset(s, 0, sizeof *s);
    s->pll_step = (int32_t)afsk_phase_step(baud, fs);
    s->cb = cb;
    s->ctx = ctx;
    s->gain = 1.0f;
}

/* Once per recovered bit: score = good - bad transitions over a window of the last
 * bits, history of 32 score bits with on/off hysteresis. DCD turns on from the 8-bit
 * window score and stays on while the 12-bit window score says so (see above).
 * noinline: runs once per bit (~2.5 % of samples); inlining it into afsk_demod_sample
 * tripled its code size and spilled float registers across __popcountsi2. */
static __attribute__((noinline)) void dcd_each_bit(afsk_slicer_t *s)
{
    s->good_hist = (s->good_hist << 1) | s->good_flag;
    s->bad_hist = (uint16_t)((s->bad_hist << 1) | s->bad_flag);
    s->good_flag = 0u;
    s->bad_flag = 0u;
    int q8 = __builtin_popcount(s->good_hist & 0xFFu) - __builtin_popcount(s->bad_hist & 0xFFu);
    int q12 = __builtin_popcount(s->good_hist & 0xFFFu) - __builtin_popcount(s->bad_hist & 0xFFFu);
    s->score = (s->score << 1) | (q8 >= DCD_SCORE_MIN ? 1u : 0u);
    s->score_stay = (s->score_stay << 1) | (q12 >= DCD_SCORE_MIN ? 1u : 0u);
    if (!s->dcd) {
        if (__builtin_popcount(s->score) >= DCD_ON) {
            s->dcd = true;
        }
    } else if (__builtin_popcount(s->score_stay) <= DCD_OFF) {
        s->dcd = false;
    }
}

/* Slicer body given the already-decided tone (1 = mark); always inlined into the per-sample
 * loops of afsk_demod_sample (a call per slicer and sample cost ~15 cycles on the board). */
static inline __attribute__((always_inline)) void slicer_step_tone(afsk_slicer_t *s, uint8_t tone)
{
    /* Step 7/8: free-running counter; the + -> - wrap is the middle of a bit. */
    int32_t prev = s->pll;
    s->pll = (int32_t)((uint32_t)s->pll + (uint32_t)s->pll_step);
    if (prev > 0 && s->pll < 0) {
        int bit = (tone == s->last_tone) ? 1 : 0;
        s->last_tone = tone;
        if (s->cb) {
            s->cb(s->ctx, bit);
        }
        dcd_each_bit(s);
    }

    if (tone != s->prev_tone) {
        /* Step 9: classify the transition against the bit clock. */
        if (s->pll > -DCD_GOOD_WIDTH && s->pll < DCD_GOOD_WIDTH) {
            s->good_flag = 1u;
        } else {
            s->bad_flag = 1u;
        }
        /* Step 7: pull the counter toward 0 at the transition (bit edge). */
        s->pll = (int32_t)((float)s->pll * (s->dcd ? PLL_INERTIA_LOCKED : PLL_INERTIA_SEARCH));
    }
    s->prev_tone = tone;
}

void afsk_slicer_update(afsk_slicer_t *s, float mark, float space)
{
    /* Step 6: tone decision, 1 = mark. */
    uint8_t tone = (mark - space > (s->gain - 1.0f) * (space - s->ref)) ? 1u : 0u;
    slicer_step_tone(s, tone);
}

/* sin(x) on [0, pi/2] to single-precision accuracy (< 1e-7); avoids pulling sinf/cosf and
 * __kernel_rem_pio2f (~3 KB flash) from libm for an init-only gain formula. */
static float poly_sin(float x)
{
    float x2 = x * x;
    return x * (1.0f - x2 * (1.0f / 6.0f - x2 * (1.0f / 120.0f -
               x2 * (1.0f / 5040.0f - x2 * (1.0f / 362880.0f - x2 * (1.0f / 39916800.0f))))));
}

/* exp(x) for small |x| (HPF pole): scale by 1/16, 7-term Taylor (< 1e-12), square 4 times.
 * Bit-for-bit equal to (float)exp(x) for every valid HPF corner/fs; avoids __ieee754_exp. */
static double small_exp(double x)
{
    double t = x * (1.0 / 16.0);
    double y = 1.0 + t * (1.0 + t * (1.0 / 2.0 + t * (1.0 / 6.0 +
               t * (1.0 / 24.0 + t * (1.0 / 120.0 + t * (1.0 / 720.0))))));
    y *= y;
    y *= y;
    y *= y;
    y *= y;
    return y;
}

/* |H| of the input high-pass y[n] = x[n] - x[n-1] + p y[n-1] at hz (w in (0, pi)). */
static float hpf_gain(float p, float hz, float fs)
{
    float half_w = (float)M_PI * hz / fs;
    float s = poly_sin(half_w);
    float cos_w = 1.0f - 2.0f * s * s; /* exact identity: cos(2a) = 1 - 2 sin^2(a) */
    float num = 2.0f * s;
    float den = sqrtf(1.0f - 2.0f * p * cos_w + p * p);
    return num / den;
}

void afsk_demod_init(afsk_demod_t *d, const afsk_demod_cfg_t *cfg, afsk_bit_cb cb, void *ctx)
{
    memset(d, 0, sizeof *d);
    float fs = cfg->fs;
    long win = (long)(fs * cfg->window_bits / cfg->baud + 0.5f);
    if (win < 4) {
        win = 4;
    } else if (win > AFSK_DEMOD_MAX_WIN) {
        win = AFSK_DEMOD_MAX_WIN;
    }
    d->win = (uint16_t)win;
    d->span_norm = cfg->span_norm;
    d->hpf_pole = (float)small_exp(-2.0 * M_PI * (double)cfg->hpf_corner_hz / (double)fs);
    d->step_mark = afsk_phase_step(cfg->mark_hz, fs);
    d->step_space = afsk_phase_step(cfg->space_hz, fs);
    d->scale_mark = 2.0f / ((float)win * hpf_gain(d->hpf_pole, cfg->mark_hz, fs));
    d->scale_space = 2.0f / ((float)win * hpf_gain(d->hpf_pole, cfg->space_hz, fs));
    unsigned ns = cfg->nslicers;
    if (ns == 0u) {
        ns = 1u;
    } else if (ns > AFSK_DEMOD_MAX_SLICERS) {
        ns = AFSK_DEMOD_MAX_SLICERS;
    }
    d->nslicers = (uint8_t)ns;
    for (unsigned k = 0; k < ns; k++) {
        afsk_slicer_init(&d->slicer[k], fs, cfg->baud, cb, ctx);
        float g = cfg->slicer_gain[k] > 0.0f ? cfg->slicer_gain[k] : 1.0f;
        afsk_slicer_set_gain(&d->slicer[k], g, cfg->span_norm ? -0.5f : 0.0f);
    }
}

static void slicer_reset(afsk_slicer_t *s)
{
    const int32_t step = s->pll_step;
    const float gain = s->gain, ref = s->ref;
    const afsk_bit_cb cb = s->cb;
    void *const ctx = s->ctx;
    memset(s, 0, sizeof *s);
    s->pll_step = step;
    s->gain = gain;
    s->ref = ref;
    s->cb = cb;
    s->ctx = ctx;
}

void afsk_demod_reset(afsk_demod_t *d)
{
    /* init costs a double exp and float sin/cos/sqrt per demodulator; the receiver reset runs
     * inside a 1 ms block, so only the signal state is cleared here */
    d->hpf_x1 = d->hpf_y1 = 0.0f;
    d->ph_mark = d->ph_space = 0u;
    d->idx = 0u;
    memset(d->ring, 0, sizeof d->ring);
    memset(d->sum, 0, sizeof d->sum);
    memset(d->fresh, 0, sizeof d->fresh);
    d->m_peak = d->m_valley = d->s_peak = d->s_valley = 0.0f;
    d->lvl_mark = d->lvl_space = 0.0f;
    for (unsigned k = 0; k < d->nslicers; k++) {
        slicer_reset(&d->slicer[k]);
    }
}

/* Peak/valley tracker with fast attack and slow decay; returns (num, den) such that
 * num / den == (normalised amplitude + 0.5), with den > 0. The slicer compares tones by
 * cross-multiplying (m_num * s_den > gain * s_num * m_den), eliminating both float divisions. */
static inline void agc_ratio(float in, float *peak, float *valley, float *num, float *den)
{
    float p = *peak;
    float v = *valley;
    if (in >= p) {
        p = in * AGC_ATTACK + p * (1.0f - AGC_ATTACK);
    } else {
        p = in * AGC_DECAY + p * (1.0f - AGC_DECAY);
    }
    if (in <= v) {
        v = in * AGC_ATTACK + v * (1.0f - AGC_ATTACK);
    } else {
        v = in * AGC_DECAY + v * (1.0f - AGC_DECAY);
    }
    *peak = p;
    *valley = v;
    float span = p - v;
    if (span < AGC_MIN_SPAN) {
        *num = 0.5f;
        *den = 1.0f;
    } else {
        *num = in - v;
        *den = span;
    }
}

/* Valley-only tracker for 300 baud (span_norm == false): same valley update as agc(), without
 * the unused peak tracker or span division (bit-exact with calling agc() and taking in - valley). */
static inline float track_valley(float in, float *valley)
{
    float v = *valley;
    if (in <= v) {
        v = in * AGC_ATTACK + v * (1.0f - AGC_ATTACK);
    } else {
        v = in * AGC_DECAY + v * (1.0f - AGC_DECAY);
    }
    *valley = v;
    return in - v;
}

void afsk_demod_sample(afsk_demod_t *d, int16_t x)
{
    /* Step 1: input high-pass at cfg->hpf_corner_hz. */
    float xf = (float)x;
    float y = xf - d->hpf_x1 + d->hpf_pole * d->hpf_y1;
    d->hpf_x1 = xf;
    d->hpf_y1 = y;

    /* Step 2: mix with the reference tones. */
    float p[4] = {
        y * afsk_cos(d->ph_mark),
        y * afsk_sin(d->ph_mark),
        y * afsk_cos(d->ph_space),
        y * afsk_sin(d->ph_space),
    };
    d->ph_mark += d->step_mark;
    d->ph_space += d->step_space;

    /* Step 3: one-bit moving sums over ring buffers. `fresh` accumulates the exact same
     * left-to-right sum over 0..win-1 so wrap resets rounding drift without a 4*win scan. */
    unsigned idx = d->idx;
    for (unsigned k = 0; k < 4; k++) {
        d->sum[k] += p[k] - d->ring[k][idx];
        d->ring[k][idx] = p[k];
        d->fresh[k] += p[k];
    }
    if (++idx >= d->win) {
        idx = 0;
        for (unsigned k = 0; k < 4; k++) {
            d->sum[k] = d->fresh[k];
            d->fresh[k] = 0.0f;
        }
    }
    d->idx = (uint16_t)idx;

    /* Step 4: tone amplitudes. */
    float am = sqrtf(d->sum[0] * d->sum[0] + d->sum[1] * d->sum[1]);
    float as = sqrtf(d->sum[2] * d->sum[2] + d->sum[3] * d->sum[3]);
    d->lvl_mark = am;
    d->lvl_space = as;

    /* Steps 5-9. Both paths reduce to lhs > gain * rhs without any float division:
     * - span_norm (1200, ref = -0.5): (am - m_v)/m_span > gain * (as - s_v)/s_span
     *   <=> (am - m_v)*s_span > gain * (as - s_v)*m_span (with den > 0).
     * - valley-only (300, ref = 0): (am - m_v) > gain * (as - s_v). */
    float lhs, rhs;
    if (d->span_norm) {
        float m_num, m_den, s_num, s_den;
        agc_ratio(am, &d->m_peak, &d->m_valley, &m_num, &m_den);
        agc_ratio(as, &d->s_peak, &d->s_valley, &s_num, &s_den);
        lhs = m_num * s_den;
        rhs = s_num * m_den;
    } else {
        lhs = track_valley(am, &d->m_valley);
        rhs = track_valley(as, &d->s_valley);
    }
    for (unsigned k = 0; k < d->nslicers; k++) {
        afsk_slicer_t *s = &d->slicer[k];
        slicer_step_tone(s, lhs > s->gain * rhs ? 1u : 0u);
    }
}

bool afsk_demod_dcd(const afsk_demod_t *d)
{
    for (unsigned k = 0; k < d->nslicers; k++) {
        if (d->slicer[k].dcd) {
            return true;
        }
    }
    return false;
}

bool afsk_demod_slicer_dcd(const afsk_demod_t *d, unsigned k)
{
    return k < d->nslicers && d->slicer[k].dcd;
}

void afsk_demod_set_slicer_ctx(afsk_demod_t *d, unsigned k, void *ctx)
{
    if (k < d->nslicers) {
        d->slicer[k].ctx = ctx;
    }
}

void afsk_slicer_set_gain(afsk_slicer_t *s, float gain, float ref)
{
    s->gain = gain;
    s->ref = ref;
}

/* 300-baud config (HF packet, 1600/1800 Hz, demodulated at fs = input / 4: 12000 or
 * 11025 Hz). Same pipeline and the same AGC, DPLL and DCD constants as 1200: they are
 * per sample or per recovered bit, and at 12 kHz a 300-baud bit is 40 samples, as a
 * 1200-baud bit is at 48 kHz. Everything else is derived from fs in afsk_demod_init.
 *
 * Window. At 200 Hz shift a one-bit window (3.33 ms) is not orthogonal (5 ms would be),
 * so each tone leaks into the other correlator; per-tone AGC copes with that. Tuning
 * record (test_afsk_demod, fs 12000, 2000 random bits after 30 flags, demod at offset 0):
 *
 * Attempt 1, window 1.0 bit, high-pass 30 Hz: every test_300_* case at BER 0 (0 / 2160
 * bits): clean at signal offsets -50, -25, 0, +25, +50 Hz; clean at fs 11025; noise
 * sigma 0.25 A; demod at +50 with twist -6 / +6 dB, sigma 0.1 A. DCD: 0 samples on in
 * 5 s of noise at sigma 3000; lock at sigma 3000 mean 6.1, max 6.9 flags (8 seeds).
 * False DCD-on events in 500 s of noise (throwaway harness): 0 at sigma 1000, 3000,
 * 7000 and 12000.
 *
 * Sweep beyond the tests (throwaway harness, 4 seeds x 2160 bits, amplitude 16000;
 * BER at noise sigma / signal offset). BER above ~1e-2 here mostly means DPLL bit slips,
 * not isolated errors, so it is coarse:
 *
 *   window  sigma 0.5A: 0 / +25 / +50 / -50 Hz    sigma 0.7A: 0 / +25 / +50 / -50 Hz
 *   1.00    0       0       1.1e-1  1.4e-2         6.4e-2  1.1e-1  2.9e-1  3.7e-1
 *   1.25    0       0       1.0e-1  1.4e-1         4.6e-4  5.9e-2  3.7e-1  3.5e-1
 *   1.50    0       0       3.2e-1  2.9e-1         0       4.8e-2  4.0e-1  4.2e-1
 *   2.00    0       2.6e-2  4.5e-1  4.4e-1         2.9e-3  3.3e-1  4.5e-1  4.4e-1
 *
 * (sigma 0.9A at offset 0: 3.3e-1 / 8.4e-2 / 9.3e-4 / 8.0e-2 for windows 1.0 / 1.25 /
 * 1.5 / 2.0.) A longer window gains about 3 dB of noise margin on a centred signal but
 * loses the +-50 Hz tolerance of a single demod. Window 1.0 was kept first (N = 1).
 *
 * Final: window 1.5 bits (60 samples at 12 kHz, 55 at 11025 Hz; AFSK_DEMOD_MAX_WIN 60,
 * +192 bytes per demod). modem_rx runs three demods 35 Hz apart, so one demod sees at most
 * +-17.5 Hz, and at 1.5 bits (5 ms) the 200 Hz tone pair is orthogonal. Measured with
 * tools/bench/bench300.sh-style files (100 frames, 48 kHz, through modem_rx with N = 3 at
 * 35 Hz; a sweep set with its own seeds, not the final bench300.sh files, on which Dire Wolf
 * decodes 85 rather than 90 at offset 0, sigma 28000), frames decoded at signal offset
 * -50 / -25 / 0 / +25 / +50 Hz:
 *
 *   window  sigma 20000            sigma 24000            sigma 28000
 *   1.00    64  87  94  84  80     14  27  29  32  21      0   2   1   2   0
 *   1.25    97 100 100 100  99     59  87  95  89  82     13  46  45  36  28
 *   1.50    99 100 100 100  99     82  97  99  98  89     31  65  89  70  45
 *
 * (Dire Wolf atest -B 300 on the same files: 23 99 100 98 30 / 0 78 100 84 2 / 0 31 90
 * 44 0.) At offset 0, sigma 26000 / 30000 / 32000: window 1.4 / 1.5 / 1.6 / 1.75 / 2.0
 * gave 90 / 92 / 91 / 89 / 54, 37 / 54 / 56 / 49 / 11, 17 / 24 / 33 / 25 / 3 frames (1.6
 * needs AFSK_DEMOD_MAX_WIN 64; 2.0 does not fit the RAM budget). Spacing 30 / 40 / 45 Hz
 * with window 1.5 trades +-25 against +-50 Hz; 35 stays. The single-demod tests at
 * +-50 Hz (clean, and with twist) still pass at 1.5.
 *
 * Decision rule (span_norm = false). With the 1200 rule (each tone normalised by its own
 * AGC span) the 1.5-bit window was still 1-2 dB behind Dire Wolf (atest -B 300, profile A)
 * at offset 0 in heavy white noise: 161 of 198 frames (81 %) on the bench300.sh offset-0
 * files. In noise the fast-attack / slow-decay peak trackers hold noise peaks for about a
 * second, and which tone's span is inflated is random, so the per-tone division shifts the
 * threshold. Comparing the amplitudes above their tracked valleys (the leakage / noise
 * floor) without the span division recovers it (see README for the benchmark). What it
 * gives up is the single-demod tolerance far off tune: clean signal at -50 / +50 Hz on one
 * demod, BER 3.3e-2 / 3.2e-3 (was 0) - not needed with three demods 35 Hz apart (each sees
 * at most +-17.5 Hz, BER 0 clean); test_afsk_demod keeps those as regression bounds.
 * Twist +-6 dB at a matched +50 Hz demod: still BER 0. Tried and not better: blends of
 * the two rules, slower peak attack, slowly smoothed spans, peak-only normalisation.
 *
 * High-pass corner: 30, 600 and 1200 Hz gave the same BER within the noise of the sweep
 * on white noise, so it stays a DC blocker (30 Hz). Unlike the 1200 path there is no
 * de-emphasis evidence for 300 baud; revisit with real HF recordings. */
#define CFG300_HPF_CORNER_HZ 30.0f
#define CFG300_WINDOW_BITS 1.5f

afsk_demod_cfg_t afsk_demod_cfg_300(float fs, float offset_hz)
{
    afsk_demod_cfg_t c = {fs, AFSK300_BAUD, AFSK300_MARK_HZ + offset_hz,
                          AFSK300_SPACE_HZ + offset_hz, CFG300_HPF_CORNER_HZ, CFG300_WINDOW_BITS, false,
                          1u, { 1.0f }};
    return c;
}

void afsk_demod_tone_levels(const afsk_demod_t *d, float *mark, float *space)
{
    *mark = d->lvl_mark * d->scale_mark;
    *space = d->lvl_space * d->scale_space;
}
