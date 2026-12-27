/*
 * Simulated DIGMO.TNC behind transport_t, answering per CUSTOM_KISS.md, with a virtual clock:
 * writes are processed at once (replies queued at now + their delay); read() returns the next
 * queued chunk whose release time is within the timeout and moves `now` to it, or moves `now`
 * by the whole timeout and returns 0.
 */
#ifndef DIGMO_FAKE_MODEM_H
#define DIGMO_FAKE_MODEM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "kiss.h"
#include "link.h"
#include "transport.h"

#define FAKE_OUT_BYTES  8192u
#define FAKE_OUT_CHUNKS 256u
#define FAKE_SENT_MAX   64

typedef struct {
    uint64_t at;  /* release time, virtual ms */
    uint16_t off; /* into out[] */
    uint16_t len;
} fake_chunk_t;

typedef struct fake_modem {
    transport_t t;                     /* first member: pass &fm->t */
    uint64_t now;                      /* virtual ms; read() advances it */
    /* state */
    char hw[32], fw[16], serial[25];
    uint8_t ptt;                       /* 0 simplex, 1 multiplex */
    char digi_call[16];                /* "" = none */
    bool digi_jumper;
    bool digi_reject;                  /* C5 02 answers 00 */
    uint8_t modem_type;                /* 1 = AFSK 1200, 2 = AFSK 300, 3 = FSK 9600, 4 = M17 */
    uint8_t m17_can;                   /* 0..15 */
    uint8_t m17_tx_invert;             /* 0/1 */
    bool no_m17;                       /* legacy firmware without M17 (omits 0x04 and ignores C9) */
    uint8_t input_gain, output_gain, output_twist, passall; int8_t input_twist;
    kiss_params_t kiss[KISS_PORTS];
    uint32_t stats[256];               /* indexed by id (1..nstats) */
    uint8_t nstats, stats_format;      /* default TNC_STAT_COUNT - 1, 1 */
    /* behaviour switches */
    bool mute;                         /* never reply */
    bool no_stats, no_twist, no_level; /* C4 01 / twist poll / level frames are never answered */
    bool ignore_tones;                 /* tone does not bump stats[14] */
    bool slow_tone_stat;               /* stats[14] shows a tone only after the next 1 s boundary */
    uint64_t tone_times[16]; int ntone_times; /* private: pending tones for slow_tone_stat */
    uint8_t loopback_reply[6];         /* status sent ok bad lost overruns for C6 01 */
    bool loopback_silent;              /* C6 01 is not answered (C6 02 still is) */
    bool boot_silent;                  /* C7 01 is not answered (the modem still resets) */
    bool boot_requested;               /* set by C7 01: the modem "resets" into the bootloader and goes mute */
    bool meter_on;                     /* C8 state */
    bool meter_busy;                   /* C8 01 replies status 2 (busy) */
    bool meter_silent;                 /* C8 is not answered */
    int meter_reply_status;            /* >=0: override C8 status byte */
    int adjust_result;                 /* -1 = no reply */
    bool save_fails;                   /* no 20 2A */
    int clamp_gain_max;                /* >=0: SET_INPUT_GAIN clamps to this */
    int16_t twist_mark, twist_space;
    int reply_delay_ms;                /* per reply */
    int data_between_replies;          /* inject N UI data frames before each reply */
    int fail_read_at_ms;               /* >=0: read() returns -1 from this time */
    int interrupt_at_ms;               /* >=0: set digmo_interrupted at this time */
    /* record of what the host sent (unescaped frames) */
    link_frame_t sent[FAKE_SENT_MAX]; int nsent;
    /* output queue (escaped bytes with release times) — private */
    kiss_dec_t dec;
    bool interrupt_fired;
    bool streaming;
    uint8_t stream_port;
    uint64_t stream_next;
    uint8_t out[FAKE_OUT_BYTES];
    size_t out_used;
    fake_chunk_t chunks[FAKE_OUT_CHUNKS];
    size_t nchunks;
} fake_modem_t;

/* Defaults: hw "DIGMO.TNC.V.1.0", fw KISS_HW_FW_VERSION, serial "0123456789ABCDEF01234567",
 * gains 0 / 255, twists 0 / 50, passall 0, KISS defaults, stats[id] = id * 10 below safe_mode (58), 0 from it,
 * format 1, adjust result 3, clamp/fail/interrupt off, no delay, twist 0x8000 (no signal).
 * Also clears digmo_interrupted. */
void fake_modem_init(fake_modem_t *fm);

/* Queue a data frame from the "air" on port, released at at_ms (virtual). */
void fake_modem_push_data(fake_modem_t *fm, uint8_t port, const uint8_t *frame, size_t n,
                          int at_ms);

/* Frames the host sent with this command nibble whose first data byte is `first`. */
int fake_modem_count_sent(const fake_modem_t *fm, uint8_t cmd, uint8_t first);

#endif
