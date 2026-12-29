/*
 * Transmit state machine (no HAL), one call per audio block in the modem task:
 *
 *   IDLE -> (frame at the head of the FIFO) ACCESS: CSMA with KISS port 0 parameters on
 *   DCD of the configured speed (the receive mute counts as busy) -> KEYED: PTT on, TXDELAY flags,
 *   the frame, further frames while the burst fits in 18 s, TXtail flags ->
 *   RELEASE: PTT stays on for the block in which the audio ended, the next one (that half is
 *   still playing) and MODEM_TX_PTT_HANG_MS more (audio latency inside the radio), then off.
 *
 * A test tone (KISS SetHardware) keys at once and plays for up to 15 s. PTT on for 20 s ends any
 * transmission (timeout). Receive mute: PTT on, or released less than 100 ms ago.
 * Time is counted in samples; limits are converted from ms with the sample rate at init.
 */
#ifndef MODEM_TX_H
#define MODEM_TX_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "afsk_mod.h"
#include "csma.h"
#include "fsk9600_mod.h"
#include "fx25.h"
#include "hdlc.h"
#include "kiss.h"
#include "m17_mod.h"
#include "modem_rx.h"

#define MODEM_TX_TIMEOUT_MS  20000u
#define MODEM_TX_BURST_MS    18000u
#define MODEM_TX_TONE_MS     15000u
#define MODEM_TX_RX_MUTE_MS  100u
#define MODEM_TX_PTT_HANG_MS 10u /* PTT held after the last audio half (radio audio latency) */

enum {
    MODEM_TX_TONE_STOP = 0,
    MODEM_TX_TONE_MARK = 1,
    MODEM_TX_TONE_SPACE = 2,
    MODEM_TX_TONE_ALT = 3
};

typedef struct {
    /* Head of the FIFO: false if empty; data valid until pop. */
    bool (*peek)(void *ctx, uint8_t *port, const uint8_t **data, size_t *len);
    void (*pop)(void *ctx);
    void *ctx;
} modem_tx_src_t;

typedef struct {
    uint32_t frames_sent;    /* frames modulated (encoded and started) */
    uint32_t timeouts;       /* PTT timeouts */
    uint32_t bursts;         /* PTT periods for frames */
    uint32_t tones;          /* tone commands accepted */
    uint32_t tones_ignored;  /* tone commands while frames are sent or after a PTT timeout */
    uint32_t encode_errors;  /* frames that did not encode (dropped) */
    uint32_t csma_deferrals; /* CSMA slots waited (draws above P) */
    uint32_t fx25_sent;      /* frames transmitted wrapped in FX.25 */
    uint32_t fx25_fallback;  /* frames too large for FX.25, sent as plain AX.25 */
} modem_tx_stats_t;

#define MODEM_TX_CHUNK_BYTES 32u /* frame bits are encoded this many bytes at a time */

typedef struct {
    /* private */
    modem_tx_src_t src;
    union {
        afsk_mod_t afsk;
        fsk9600_mod_t fsk9600;
        m17_mod_t m17;
    } mod;
    csma_t csma;
    uint8_t chunk[MODEM_TX_CHUNK_BYTES]; /* the modulator reads it until it asks for the next */
    uint8_t fx25_buf[FX25_MAX_TX_BYTES]; /* encoded FX.25 tag + RS codeword */
    size_t fx25_bits;
    size_t fx25_pos;
    bool fx25_active;
    uint8_t fx25_mode; /* fx25_mode_t (default FX25_MODE_OFF) */
    hdlc_tx_stream_t stream;
    bool src_held;      /* the head frame is being streamed and is not popped yet */
    bool test;          /* silent test transmission: keyed activity without PTT */
    bool test_pending;  /* the test frame is not started yet */
    bool hold;          /* queued frames and tones are not started */
    const uint8_t *test_frame;
    size_t test_len;
    uint8_t flags[8];    /* 8 HDLC flags */
    uint8_t tone_pat[8]; /* repeated tone bits */
    uint8_t tone_first[8];
    float fs;
    float spb; /* samples per bit at the active speed */
    uint32_t timeout_s, budget_s, tone_s, mute_s, hang_s;
    uint8_t state, seg, port, tone_mode;
    uint8_t speed;     /* active modem_speed_t */
    uint8_t out_gain;  /* saved for re-apply on speed switch */
    uint8_t out_twist; /* saved for re-apply on speed switch */
    uint8_t m17_can;   /* M17 Channel Access Number 0..15 */
    bool m17_tx_invert; /* M17 4FSK TX polarity inversion */
    uint32_t txdelay_ms; /* active burst TXDELAY in ms (used by M17 preamble) */
    bool tone;         /* the keyed activity is a tone */
    bool tone_stop;    /* stop requested */
    bool first_seg;    /* next segment starts the modulator */
    bool ptt;
    bool timeout_ev;
    uint32_t hold_blocks; /* RELEASE: blocks left with PTT on */
    unsigned burst_frames;
    unsigned tail_flags;
    uint32_t flags_left;
    uint32_t keyed_s;   /* samples since keying */
    uint32_t tone_left; /* tone samples left */
    uint32_t since_release;
    modem_tx_stats_t stats;
} modem_tx_t;

void modem_tx_init(modem_tx_t *tx, float fs, modem_speed_t speed, const modem_tx_src_t *src,
                   uint32_t seed);

/* Switch the active modulator speed when idle (preserves output gain and twist).
 * Returns false without changing state if the transmitter is not idle. */
bool modem_tx_set_speed(modem_tx_t *tx, modem_speed_t speed);

/* Return the currently configured speed. */
modem_speed_t modem_tx_speed(const modem_tx_t *tx);

/* One block: always writes n samples (0 = silence). dcd = active speed's raw DCD. Returns the
 * PTT state the caller must apply for this block. */
bool modem_tx_process(modem_tx_t *tx, const kiss_params_t params[KISS_PORTS], bool dcd,
                      int16_t *out, size_t n);

/* Tone command from the host; port >= KISS_PORTS or mode > 3 is ignored. */
void modem_tx_tone(modem_tx_t *tx, uint8_t port, uint8_t mode);

/* Output level (Mobilinkd TNC3 output gain and twist): mark amplitude =
 * 16000 * 10^(-(255 - gain) * 0.005) * min(1, (100 - twist) / 50), space = the same base *
 * min(1, twist / 50). 255/50 = full level, equal tones (the default). Takes effect at the next
 * sample; the phase is untouched. */
void modem_tx_set_output(modem_tx_t *tx, uint8_t gain, uint8_t twist);

/* Configure M17 CAN (0..15) and TX polarity inversion; preserved across speed switches. */
void modem_tx_set_m17_cfg(modem_tx_t *tx, uint8_t can, bool tx_invert);

/* Configure FX.25 TX mode (fx25_mode_t: off/16/32/64/auto); invalid values clamp to off.
 * Preserved across speed switches. */
void modem_tx_set_fx25(modem_tx_t *tx, uint8_t mode);

/* PTT on, or released less than MODEM_TX_RX_MUTE_MS ago. */
bool modem_tx_rx_muted(const modem_tx_t *tx);

/* True once per PTT timeout (for the ERROR LED). */
bool modem_tx_take_timeout(modem_tx_t *tx);

void modem_tx_get_stats(const modem_tx_t *tx, modem_tx_stats_t *s);

/* Nothing keyed, nothing in RELEASE, no tone, and the source is empty. */
bool modem_tx_idle(const modem_tx_t *tx);

/* While on: queued frames are not started (IDLE stays IDLE), tone commands are ignored
 * (counted in tones_ignored). A transmission already keyed is not affected. */
void modem_tx_hold(modem_tx_t *tx, bool on);

/* One frame without PTT: no CSMA, TXDELAY flags, frame, TXtail flags of p; the receive mute is
 * not started; not counted in frames_sent/bursts. False (nothing started) unless the state is
 * IDLE, or if len is 0 or above KISS_MAX_DATA. frame must stay valid until modem_tx_test_busy()
 * is false. The source is never touched. */
bool modem_tx_test_start(modem_tx_t *tx, uint8_t port, const uint8_t *frame, size_t len,
                         const kiss_params_t *p);

/* The test frame's audio is still being produced (false in the block after its last sample). */
bool modem_tx_test_busy(const modem_tx_t *tx);

#endif /* MODEM_TX_H */
