/* AFSK receive chain (HAL-free), running one configured speed at a time (1200 or 300 baud):
 *
 *   1200 baud: samples -> band-pass FIR -> 1200 demod (HPF), 1200_N slicers -> HDLC each -> dedupe
 *   300 baud:  samples -> decim4 (fs/4) -> MODEM_RX_300_N shifted demods -> HDLC each -> dedupe
 *
 * The 1200 and 300 demodulator chains share memory via a union and a common channel array
 * (ch[MODEM_RX_MAX_CHAN]), keeping only the configured speed active. Switching speed at runtime
 * via modem_rx_set_speed() re-initialises the union cleanly for the new speed while preserving
 * statistics, input twist, hooks and profile clock.
 *
 * The 300 path runs when fs/4 keeps both 300-baud tones (+50 Hz) below 0.4 * fs/4 and the 1.5-bit
 * window fits AFSK_DEMOD_MAX_WIN, i.e. for fs in about [18.5, 48.4] kHz.
 *
 * Reporting rules:
 * - Good frames: reported unless an equal frame (same length and FCS) was already reported
 *   within one minimal air time of that frame at the active speed ((len + 2) * 8 bit periods);
 *   dropped copies are counted in `duplicates`.
 * - Bad-FCS frames: per channel (slicer), only while that slicer's DCD is on (else counted in
 *   `dropped`). With more than one channel, a bad frame is dropped (counted in `dropped`) if a
 *   good frame of any length closed within one bit on another channel; to see a good frame that
 *   closes up to a bit later, such a bad frame is reported one bit after it closed. At 1200 the
 *   copies of one bad frame from several slicers are reported once (later copies within 8 bits
 *   are dropped); at 300 bad frames are not deduplicated. */
#ifndef MODEM_RX_H
#define MODEM_RX_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "afsk_demod.h"
#include "bpf_fir.h"
#include "decim4.h"
#include "fsk9600_demod.h"
#include "fx25.h"
#include "hdlc.h"
#include "m17_demod.h"
#include "rs.h"

/* Modem speed (0: 1200 baud, 1: 300 baud, 2: 9600 baud G3RUH, 3: M17 Packet). */
typedef enum {
    MODEM_SPEED_1200 = 0,
    MODEM_SPEED_300 = 1,
    MODEM_SPEED_9600 = 2,
    MODEM_SPEED_M17 = 3,
    MODEM_SPEED_COUNT = 4
} modem_speed_t;

/* Number of 300-baud demods and the spacing of their reference offsets (Hz): offsets are
 * (k - (N - 1) / 2) * spacing, k = 0..N-1, i.e. centred on 0. Overridable at compile time
 * for measurements only. */
#ifndef MODEM_RX_300_N
#define MODEM_RX_300_N 3
#endif
#ifndef MODEM_RX_300_SPACING_HZ
#define MODEM_RX_300_SPACING_HZ 35.0f
#endif

/* Slicers on the 1200-baud demod (one channel each) and their space gains (slicer 0 = 1.0,
 * the single-slicer decision). Overridable at compile time for measurements only. */
#ifndef MODEM_RX_1200_N
#define MODEM_RX_1200_N 3
#endif
#ifndef MODEM_RX_1200_GAINS
#define MODEM_RX_1200_GAINS { 1.0f, 0.794f, 1.259f } /* 0, -2, +2 dB; see afsk_demod.c */
#endif

/* Input band-pass FIR of the 1200 path (bpf_fir) and the 1200 high-pass corner used with it
 * (AFSK_DEMOD_CFG_1200 keeps 900 Hz: without the band-pass in front 30 Hz breaks de-emphasized
 * audio). Length in 1200-baud bits, so the filter is the same at 44.1 and 48 kHz. Bypassed when
 * MODEM_RX_BPF_HI_HZ >= 0.45 * fs (fs below ~5.8 kHz). Overridable at compile time for
 * measurements only (tools/bench/tune_bpf.sh); tuning and held-out results in afsk_demod.c. */
#ifndef MODEM_RX_BPF_BITS
#define MODEM_RX_BPF_BITS 5.0f
#endif
#ifndef MODEM_RX_BPF_LO_HZ
#define MODEM_RX_BPF_LO_HZ 800.0f
#endif
#ifndef MODEM_RX_BPF_HI_HZ
#define MODEM_RX_BPF_HI_HZ 2600.0f
#endif
#ifndef MODEM_RX_1200_HPF_HZ
#define MODEM_RX_1200_HPF_HZ 30.0f
#endif

#define MODEM_RX_MAX_CHAN_AFSK \
    (MODEM_RX_1200_N > MODEM_RX_300_N ? MODEM_RX_1200_N : MODEM_RX_300_N)
#define MODEM_RX_MAX_CHAN \
    (MODEM_RX_MAX_CHAN_AFSK > FSK9600_MAX_SLICERS ? MODEM_RX_MAX_CHAN_AFSK : FSK9600_MAX_SLICERS)

/* Ring of recently reported good frames, for duplicate suppression. */
#define MODEM_RX_RECENT 8

typedef struct {
    /* len excludes the FCS; the pointer is valid only during the call. */
    void (*frame)(void *ctx, modem_speed_t speed, const uint8_t *frame, size_t len, bool fcs_ok);
    void (*dcd)(void *ctx, bool on); /* combined: on while any active slicer has DCD; on change */
    void *ctx;
} modem_rx_cb_t;

typedef struct {
    uint32_t dropped;        /* bad-FCS frames not reported (no DCD, or shadowed by a good one) */
    uint32_t duplicates;     /* good frames not reported because an equal one was reported */
    uint32_t fx25_ok;        /* FX.25 codewords decoded cleanly (including 0-error fast path) */
    uint32_t fx25_err_bytes; /* cumulative byte errors corrected by Reed-Solomon */
    uint32_t fx25_bad;       /* FX.25 tag matches whose RS codeword was uncorrectable */
} modem_rx_stats_t;

struct modem_rx;

/* One slicer of one demod with its HDLC receiver. */
typedef struct {
    hdlc_rx_t hdlc;
    fx25_rx_t fx25;
    struct modem_rx *rx;
    const afsk_demod_t *demod;
    uint32_t good_t;      /* sample index when this channel last closed a good frame */
    uint16_t good_len;    /* its length (0: none yet) */
    uint16_t pending_len; /* bad frame held for one bit (hold_bad; 0: none) */
    uint32_t pending_t;   /* sample index when it closed */
    uint8_t slicer;       /* slicer index in demod */
    uint8_t speed;        /* modem_speed_t */
    bool hold_bad;        /* bad frames wait one bit for a good twin (more than one channel) */
} modem_rx_chan_t;

/* Per-sample hook: 1200 mark/space tone levels (input counts) and the 1200 DCD. */
typedef void (*modem_rx_level_fn)(void *ctx, float mark, float space, bool dcd);

/* Optional per-chunk hook receiving 800-2600 Hz band-pass output (1200 mode) or HPF-filtered
 * 12 kHz decimated samples (300 mode). */
typedef void (*modem_rx_bpf_fn)(void *ctx, const int16_t *samples, size_t n);

typedef struct {
    uint32_t t;   /* sample index when reported */
    uint16_t len; /* 0: empty slot */
    uint16_t fcs;
} modem_rx_recent_t;

/* Optional cycle counter for the stage profile (the board passes the DWT counter). */
typedef uint32_t (*modem_rx_clock_fn)(void);

/* Clock ticks spent in the last modem_rx_process() call, by stage. In 1200 mode path300 is 0;
 * in 300 mode bpf is 0 and path300 measures decim4 + the 300 demods + their HDLC. */
typedef struct {
    uint32_t bpf;      /* 1200 input band-pass */
    uint32_t path300;  /* decim4 + the 300 demods + their HDLC */
    uint32_t path9600; /* 9600 G3RUH demod + HDLC */
    uint32_t path_m17; /* M17 Packet 4FSK demod + incremental Viterbi */
} modem_rx_prof_t;

typedef struct modem_rx {
    union {
        struct {
            bpf_fir_t bpf;
            afsk_demod_t demod;
        } m1200;
        struct {
            decim4_t decim;
            afsk_demod_t demod[MODEM_RX_300_N];
        } m300;
        fsk9600_demod_t m9600;
        m17_demod_t m17;
    } u;
    modem_rx_chan_t ch[MODEM_RX_MAX_CHAN];
    hdlc_rx_t fx25_hdlc;     /* dedicated post-RS HDLC extractor (never clobbers live ch->hdlc) */
    rs_scratch_t rs_scratch; /* shared RS decoder workspace (kept off the RTOS stack) */
    modem_rx_recent_t recent[MODEM_RX_RECENT];
    modem_rx_cb_t cb;
    modem_rx_stats_t stats;
    uint32_t t;       /* input sample counter (wraps; compared by unsigned difference) */
    uint32_t bit_len; /* one bit in input samples for the active speed */
    uint32_t bad_t;   /* when the last held 1200 bad frame was reported */
    bool bad_seen;    /* bad_t is valid */
    uint8_t recent_next;
    uint8_t nchan;    /* active channels in ch[] (MODEM_RX_1200_N or MODEM_RX_300_N) */
    uint8_t speed;    /* active modem_speed_t */
    bool en_300;      /* 300-baud path valid for this fs */
    bool dcd;
    bool bpf_on;          /* 1200 input band-pass active (false: bypassed at low fs) */
    uint8_t pending_mask; /* bit k: ch[k].pending_len != 0 */
    int8_t twist;         /* as given to modem_rx_set_twist (clamped) */
    uint8_t m17_can;      /* M17 Channel Access Number 0..15, preserved across resets */
    int16_t meter_x1;     /* 300-baud meter HPF stage 1 state */
    int32_t meter_y1;
    int32_t meter_x2;     /* 300-baud meter HPF stage 2 state */
    int32_t meter_y2;
    float fs;             /* as given to modem_rx_init */
    modem_rx_level_fn level_fn; /* optional per-sample 1200 tone level hook */
    void *level_ctx;
    modem_rx_bpf_fn bpf_fn; /* optional per-chunk band-pass / meter hook */
    void *bpf_ctx;
    fx25_raw_cb fx25_raw_cb; /* optional async RS handoff (NULL = decode in modem_rx) */
    void *fx25_raw_ctx;
    modem_rx_clock_fn clock; /* NULL: no stage profile */
    modem_rx_prof_t prof;
} modem_rx_t;

/* cb must be non-NULL and is copied; its frame and dcd members may each be NULL.
 * fs in [4800, 57600] Hz (the tested range); 300 baud runs only for fs in about [18.5, 48.4] kHz. */
void modem_rx_init(modem_rx_t *rx, float fs, modem_speed_t speed, const modem_rx_cb_t *cb);

/* Switch active speed cleanly (re-initialises the union for the new speed and resets signal state
 * while keeping stats, twist, hooks and profile clock). Same speed behaves like modem_rx_reset. */
void modem_rx_set_speed(modem_rx_t *rx, modem_speed_t speed);

/* Return the currently configured speed. */
modem_speed_t modem_rx_speed(const modem_rx_t *rx);

/* Process n samples. DCD is checked after every sample (1200) or decimated sample (300). */
void modem_rx_process(modem_rx_t *rx, const int16_t *x, size_t n);

void modem_rx_get_stats(const modem_rx_t *rx, modem_rx_stats_t *out);

/* DCD of one speed (false when that speed is not the active speed). */
bool modem_rx_speed_dcd(const modem_rx_t *rx, modem_speed_t speed);

/* Input twist in dB (clamped -3..9), Mobilinkd range: about the dB the space tone arrives weaker
 * than mark (de-emphasized audio). Stored across speed switches and applied to the 1200 slicers
 * whenever 1200 baud is active. 0 = the default gains. */
void modem_rx_set_twist(modem_rx_t *rx, int8_t db);

/* Optional hook called after every 1200 demod sample (NULL = none, the default). */
void modem_rx_set_level_hook(modem_rx_t *rx, modem_rx_level_fn fn, void *ctx);

/* Optional hook called per chunk with band-pass (1200) or HPF decimated (300) samples. */
void modem_rx_set_bpf_hook(modem_rx_t *rx, modem_rx_bpf_fn fn, void *ctx);

/* Optional raw FX.25 codeword handoff callback (NULL = decode synchronously inside modem_rx). */
void modem_rx_set_fx25_raw_cb(modem_rx_t *rx, fx25_raw_cb cb, void *ctx);

/* Re-initialise the receiver for the current speed (keeping BPF taps and demod constants)
 * while preserving statistics, input twist, level/BPF hooks and profile clock. */
void modem_rx_reset(modem_rx_t *rx);

/* Stage profile (instrumentation): NULL clock = off, the default. */
void modem_rx_set_clock(modem_rx_t *rx, modem_rx_clock_fn fn);
void modem_rx_get_prof(const modem_rx_t *rx, modem_rx_prof_t *out);

/* Set M17 Channel Access Number (0..15); stored across speed switches and resets. */
void modem_rx_set_m17_can(modem_rx_t *rx, uint8_t can);

#endif /* MODEM_RX_H */
