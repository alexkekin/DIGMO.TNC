#include "bpf_fir.h"

#ifndef BPF_FIR_FIXED_48K
#include <math.h>
#endif
#include <string.h>

#if defined(__ARM_FEATURE_DSP)
#include <arm_acle.h>
#endif

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#ifdef BPF_FIR_FIXED_48K
_Static_assert(sizeof(bpf_fir_t) <= 840u, "fixed-48k bpf_fir_t must stay within 840 B");
#else
_Static_assert(sizeof(bpf_fir_t) <= 1800u, "bpf_fir_t must stay within the 1.8 KB RAM budget");
#endif
_Static_assert(offsetof(bpf_fir_t, hist) % 4u == 0u, "bpf_fir_block reads hist as int16 pairs");

/* Symmetric half-table (taps 0..100, pad 0) for fs = 48000 Hz, 201 taps (5 bits at 1200 baud),
 * 800-2600 Hz Hamming-windowed sinc, scaled by 2^18. Verified tap-for-tap in test_bpf_fir.c. */
_Alignas(4) const int16_t bpf_fir_48k_coef[BPF_FIR_48K_HALF + 1u] = {
       91,    106,    116,    118,    112,     98,     75,     44,      9,    -29,    -67,   -101,
     -128,   -145,   -150,   -142,   -122,    -93,    -60,    -26,      0,     13,      7,    -21,
      -73,   -148,   -240,   -341,   -441,   -528,   -590,   -616,   -598,   -532,   -420,   -269,
      -89,    101,    285,    442,    555,    611,    605,    536,    417,    263,    100,    -44,
     -140,   -162,    -90,     85,    360,    721,   1138,   1573,   1980,   2313,   2527,   2586,
     2471,   2176,   1720,   1136,    477,   -195,   -809,  -1302,  -1617,  -1720,  -1598,  -1268,
     -778,   -198,    379,    849,   1108,   1064,    648,   -175,  -1396,  -2963,  -4778,  -6702,
    -8567, -10190, -11387, -11991, -11872, -10947,  -9197,  -6665,  -3466,    227,   4193,   8175,
    11905,  15126,  17608,  19173,  19708,      0,
};

unsigned bpf_fir_taps(float fs, float baud, float bits)
{
    float len = bits * fs / baud;
    unsigned n = len > 0.0f ? 2u * (unsigned)(len * 0.5f) + 1u : 1u;
    return n < 3u ? 3u : n;
}

#ifdef BPF_FIR_FIXED_48K
bool bpf_fir_init(bpf_fir_t *f, float fs, unsigned ntaps, float lo_hz, float hi_hz)
{
    if (fs != 48000.0f || ntaps != BPF_FIR_48K_TAPS || lo_hz != 800.0f || hi_hz != 2600.0f) {
        return false;
    }
    memset(f, 0, sizeof *f);
    f->coef = bpf_fir_48k_coef;
    f->ntaps = BPF_FIR_48K_TAPS;
    f->shift = BPF_FIR_48K_SHIFT;
    return true;
}
#else
static double sinc(double x)
{
    return x == 0.0 ? 1.0 : sin(M_PI * x) / (M_PI * x);
}

/* Tap n of the Hamming-windowed band-pass (lo, hi: normalised to fs), before scaling. */
static double tap(unsigned n, unsigned ntaps, double lo, double hi)
{
    double m = (double)n - (double)(ntaps - 1u) / 2.0;
    double w = 0.54 - 0.46 * cos(2.0 * M_PI * (double)n / (double)(ntaps - 1u));
    return (2.0 * hi * sinc(2.0 * hi * m) - 2.0 * lo * sinc(2.0 * lo * m)) * w;
}

bool bpf_fir_init(bpf_fir_t *f, float fs, unsigned ntaps, float lo_hz, float hi_hz)
{
    if (ntaps < 3u || ntaps > BPF_FIR_MAX_TAPS || (ntaps & 1u) == 0u || !(lo_hz > 0.0f) ||
        !(lo_hz < hi_hz) || !(hi_hz < 0.5f * fs)) {
        return false;
    }
    /* No tap array on the stack (the modem task stack is 1 KB): the taps are computed twice,
     * first for the gain, then scaled into coef. Gain at the band centre f0 of the symmetric
     * (type I) filter: |h[mid] + 2 * sum_{n<mid} h[n] cos(2 pi f0 (n - mid))|. */
    const unsigned half = (ntaps + 1u) / 2u;
    const double lo = (double)lo_hz / (double)fs, hi = (double)hi_hz / (double)fs;
    const double f0 = (lo + hi) / 2.0, mid = (double)(ntaps - 1u) / 2.0;
    double g = 0.0;
    for (unsigned n = 0; n < half; n++) {
        double m = (double)n - mid;
        g += (n + 1u == half ? 1.0 : 2.0) * tap(n, ntaps, lo, hi) * cos(2.0 * M_PI * f0 * m);
    }
    const double k = 1.0 / fabs(g);
    /* Scale: the largest power of two that keeps the largest tap within int16 after rounding. */
    double big = 0.0;
    for (unsigned n = 0; n < half; n++) {
        double a = fabs(tap(n, ntaps, lo, hi) * k);
        big = a > big ? a : big;
    }
    int shift = 30;
    while (shift > 15 && lrint(ldexp(big, shift)) > 32767) {
        shift--;
    }
    memset(f, 0, sizeof *f);
    for (unsigned n = 0; n < half; n++) {
        int16_t q = (int16_t)lrint(ldexp(tap(n, ntaps, lo, hi) * k, shift));
        f->coef[n] = q;
        f->coef[ntaps - 1u - n] = q;
    }
    f->ntaps = (uint16_t)ntaps;
    f->shift = (uint8_t)shift;
    return true;
}
#endif

void bpf_fir_reset(bpf_fir_t *f)
{
    memset(f->hist, 0, sizeof f->hist);
    f->pos = 0;
}

/* Two int16 from p (any 2-byte alignment; the M4 loads it with one unaligned LDR). */
static inline int32_t load2(const int16_t *p)
{
    int32_t v;
    memcpy(&v, p, sizeof v);
    return v;
}

/* acc + lo(a) * lo(b) + hi(a) * hi(b) with signed 16-bit halves: SMLALD. */
static inline int64_t dual_mac(int64_t acc, int32_t a, int32_t b)
{
#if defined(__ARM_FEATURE_DSP)
    return __smlald(a, b, acc);
#else
    uint32_t ua = (uint32_t)a, ub = (uint32_t)b;
    int32_t lo = (int32_t)(int16_t)(ua & 0xFFFFu) * (int16_t)(ub & 0xFFFFu);
    int32_t hi = (int32_t)(int16_t)(ua >> 16) * (int16_t)(ub >> 16);
    return acc + lo + hi;
#endif
}

static inline int16_t finish(const bpf_fir_t *f, int64_t acc)
{
    /* round half up; >> of a negative int64 is arithmetic on both GCC targets */
    int64_t y = (acc + ((int64_t)1 << (f->shift - 1u))) >> f->shift;
    if (y > 32767) {
        return 32767;
    }
    if (y < -32768) {
        return -32768;
    }
    return (int16_t)y;
}

/* The filter is symmetric (coef[j] == coef[n - 1 - j], n odd), so it is computed folded:
 *   acc = 2 * sum_{j < mid} coef[j] * ((w[j] + w[n - 1 - j]) >> 1) + coef[mid] * w[mid]
 * with mid = (n - 1) / 2: half the multiplies. The pair sum needs 17 bits, so it is halved
 * (arithmetic shift, as SHADD16 does) to fit an int16 lane of SMLALD. Halving is exact when the
 * pair sum is even, which it always is on the board (ADC samples are multiples of 16): there the
 * output equals the plain dot product over all taps. On odd input (WAV files on the PC) an odd
 * pair sum loses its lowest bit; PC and board run this same arithmetic either way. */

/* Per int16 lane: (a + b) >> 1, signed: SHADD16. */
static inline int32_t shadd16(int32_t a, int32_t b)
{
#if defined(__ARM_FEATURE_DSP)
    return __shadd16(a, b);
#else
    uint32_t ua = (uint32_t)a, ub = (uint32_t)b;
    int32_t lo = ((int32_t)(int16_t)(ua & 0xFFFFu) + (int16_t)(ub & 0xFFFFu)) >> 1;
    int32_t hi = ((int32_t)(int16_t)(ua >> 16) + (int16_t)(ub >> 16)) >> 1;
    return (int32_t)(((uint32_t)hi << 16) | ((uint32_t)lo & 0xFFFFu));
#endif
}

/* acc + lo(a) * hi(b) + hi(a) * lo(b) with signed 16-bit halves: SMLALDX. */
static inline int64_t dual_macx(int64_t acc, int32_t a, int32_t b)
{
#if defined(__ARM_FEATURE_DSP)
    return __smlaldx(a, b, acc);
#else
    uint32_t ua = (uint32_t)a, ub = (uint32_t)b;
    int32_t p = (int32_t)(int16_t)(ua & 0xFFFFu) * (int16_t)(ub >> 16);
    int32_t q = (int32_t)(int16_t)(ua >> 16) * (int16_t)(ub & 0xFFFFu);
    return acc + p + q;
#endif
}

/* Low half of b, high half of a: PKHBT. Inline asm on the board: the C form compiles to three
 * instructions and made the folded loop spill its accumulators (measured: slower than unfolded). */
static inline int32_t pk(int32_t b, int32_t a)
{
#if defined(__ARM_FEATURE_DSP)
    int32_t r;
    __asm__("pkhbt %0, %1, %2" : "=r"(r) : "r"(b), "r"(a));
    return r;
#else
    return (int32_t)(((uint32_t)b & 0xFFFFu) | ((uint32_t)a & 0xFFFF0000u));
#endif
}

static inline int32_t half_sum(int16_t a, int16_t b)
{
    return ((int32_t)a + b) >> 1;
}

/* Folded dot products of the windows starting at hist[t] (*lo) and hist[t + 1] (*hi), sharing
 * every coefficient load. All history loads are aligned pairs at even indices; the mirrored half
 * is repacked with PKHBT, and the window whose pairs come out swapped uses SMLALDX. The loops are
 * not unrolled on purpose: unrolling spilled the int64 accumulators to the stack. */
static void dot2(const bpf_fir_t *f, unsigned t, int64_t *lo, int64_t *hi)
{
    const unsigned n = f->ntaps, mid = (n - 1u) / 2u;
    const int16_t *c = f->coef;
    const int16_t *hs = f->hist;
    int64_t a0 = 0, a1 = 0;
    unsigned j = 0;
    if ((t & 1u) == 0u) {
        const int16_t *h = &hs[t];
        int32_t fa = load2(h);               /* hist[t + j], hist[t + j + 1] */
        int32_t bb = load2(&hs[t + n - 1u]); /* hist[t + n - 1 - j], hist[t + n - j] */
        for (; j + 1u < mid; j += 2u) {
            int32_t fb = load2(&h[j + 2u]);
            int32_t ba = load2(&hs[t + n - 3u - j]);
            int32_t cw = load2(&c[j]);
            a0 = dual_mac(a0, shadd16(fa, pk(bb, ba)), cw);
            a1 = dual_macx(a1, shadd16(pk(fb, fa), bb), cw);
            fa = fb;
            bb = ba;
        }
    } else {
        const int16_t *g = &hs[t + 1u];     /* t odd: t + 1 even, t - 1 >= 0 */
        int32_t prev = load2(g - 2);
        int32_t aw = load2(&g[n - 1u]);
        for (; j + 1u < mid; j += 2u) {
            int32_t fa = load2(&g[j]);
            int32_t bw = load2(&g[n - 3u - j]);
            int32_t cw = load2(&c[j]);
            a1 = dual_mac(a1, shadd16(fa, pk(aw, bw)), cw);
            a0 = dual_macx(a0, shadd16(pk(fa, prev), bw), cw);
            prev = fa;
            aw = bw;
        }
    }
    /* odd mid: the last pair alone */
    const int16_t *w0 = &hs[t], *w1 = &hs[t + 1u];
    for (; j < mid; j++) {
        a0 += (int32_t)c[j] * half_sum(w0[j], w0[n - 1u - j]);
        a1 += (int32_t)c[j] * half_sum(w1[j], w1[n - 1u - j]);
    }
    *lo = 2 * a0 + (int32_t)c[mid] * w0[mid];
    *hi = 2 * a1 + (int32_t)c[mid] * w1[mid];
}

void bpf_fir_block(bpf_fir_t *f, const int16_t *x, int16_t *y, size_t m)
{
    const unsigned n = f->ntaps;
    size_t i = 0;
    while (i < m) {
        unsigned p = f->pos;
        if (i + 1u < m && p + 1u < n) {
            /* samples i and i + 1 go to p and p + 1 (no wrap between them). Window i is
             * hist[p+1 .. p+n], window i+1 is hist[p+2 .. p+n+1]: write sample i + 1 only to
             * its mirror p + 1 + n first, so window i still sees its oldest sample at p + 1. */
            f->hist[p] = x[i];
            f->hist[p + n] = x[i];
            f->hist[p + 1u + n] = x[i + 1u];
            int64_t a0, a1;
            dot2(f, p + 1u, &a0, &a1);
            f->hist[p + 1u] = x[i + 1u];
            y[i] = finish(f, a0);
            y[i + 1u] = finish(f, a1);
            f->pos = (uint16_t)(p + 2u == n ? 0u : p + 2u);
            i += 2u;
        } else {
            y[i] = bpf_fir_sample(f, x[i]);
            i++;
        }
    }
}

int16_t bpf_fir_sample(bpf_fir_t *f, int16_t x)
{
    const unsigned n = f->ntaps;
    unsigned pos = f->pos;
    f->hist[pos] = x;
    f->hist[pos + n] = x;
    /* window w[0..n-1] = hist[pos+1 .. pos+n]: oldest first, newest (x) last; the filter is
     * symmetric, so w[j] meets coef[j]. Folded exactly as in dot2 (same int64 terms), so the
     * block and per-sample paths agree on any input; this path runs only at the history wrap
     * and for an odd sample left over in a block, so it stays plain C. */
    const int16_t *w = &f->hist[pos + 1u];
    const int16_t *c = f->coef;
    const unsigned mid = (n - 1u) / 2u;
    int64_t acc = 0;
    for (unsigned j = 0; j < mid; j++) {
        acc += (int32_t)c[j] * half_sum(w[j], w[n - 1u - j]);
    }
    acc = 2 * acc + (int32_t)c[mid] * w[mid];
    f->pos = (uint16_t)(pos + 1u == n ? 0u : pos + 1u);
    return finish(f, acc);
}
