/*
 * KISS framing (no HAL): a byte-at-a-time decoder for the host -> TNC stream with per-port
 * parameters, and an encoder for TNC -> host data frames.
 *
 * Port = high nibble of the command byte (only port 0 is supported; ports 1..15 are ignored),
 * command = low nibble; the byte 0xFF (return) is a command of its own. Frames that are too long
 * or carry a bad escape are dropped and counted; the decoder resynchronises on the next FEND.
 */
#ifndef KISS_H
#define KISS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define KISS_FEND  0xC0u
#define KISS_FESC  0xDBu
#define KISS_TFEND 0xDCu
#define KISS_TFESC 0xDDu

#define KISS_MAX_DATA 338u                      /* AX.25 frame without FCS */
#define KISS_ENC_MAX  (2u * KISS_MAX_DATA + 3u) /* 679: FEND, cmd, escaped data, FEND */
#define KISS_PORTS    1u

enum {
    KISS_CMD_DATA = 0,
    KISS_CMD_TXDELAY = 1,
    KISS_CMD_P = 2,
    KISS_CMD_SLOTTIME = 3,
    KISS_CMD_TXTAIL = 4,
    KISS_CMD_FULLDUPLEX = 5,
    KISS_CMD_SETHW = 6,
    KISS_CMD_RETURN = 0xFF
};

typedef struct {
    uint8_t txdelay;     /* 10 ms units, default 50 */
    uint8_t persist;     /* p = (persist + 1) / 256, default 63 */
    uint8_t slot_time;   /* 10 ms units, default 10 */
    uint8_t txtail;      /* 10 ms units, default 0 */
    uint8_t full_duplex; /* default 0 */
} kiss_params_t;

/* txdelay 50, persist 63, slot_time 10, txtail 0, full_duplex 0 */
#define KISS_PARAMS_DEFAULT { 50u, 63u, 10u, 0u, 0u }

typedef struct {
    uint32_t data_frames;  /* data frames passed to on_data */
    uint32_t param_frames; /* parameter frames applied */
    uint32_t ignored;      /* 0xFF, unknown command, port >= KISS_PORTS, empty data */
    uint32_t hw_frames;    /* SetHardware frames with a value (passed to on_hw if set) */
    uint32_t too_long;     /* more than 1 + KISS_MAX_DATA unescaped bytes */
    uint32_t bad_escape;   /* FESC not followed by TFEND/TFESC */
    uint32_t no_value;     /* parameter frame without a value byte */
} kiss_dec_stats_t;

/* A data frame from the host; data is valid only during the call. */
typedef void (*kiss_data_fn)(void *ctx, uint8_t port, const uint8_t *data, size_t len);

/* A SetHardware frame (at least one byte) from the host; data valid only during the call. */
typedef void (*kiss_hw_fn)(void *ctx, uint8_t port, const uint8_t *data, size_t len);

typedef struct {
    /* private */
    uint8_t buf[1u + KISS_MAX_DATA]; /* command byte + data */
    size_t len;
    bool synced;  /* a FEND has been seen */
    bool esc;     /* previous byte was FESC */
    bool discard; /* current frame is too long or badly escaped */
    kiss_data_fn on_data;
    void *ctx;
    kiss_hw_fn on_hw;
    void *hw_ctx;
    /* readable */
    kiss_params_t params[KISS_PORTS];
    kiss_dec_stats_t stats;
} kiss_dec_t;

/* Reset the decoder; parameters of every port to the defaults. */
void kiss_dec_init(kiss_dec_t *d, kiss_data_fn on_data, void *ctx);

/* Set the SetHardware callback (none after kiss_dec_init). */
void kiss_dec_set_hw(kiss_dec_t *d, kiss_hw_fn on_hw, void *ctx);

/* Drop a partly received frame and ignore input until the next FEND (after a USB reconnect,
 * so a frame cut off mid-way is never completed by the host's next FEND). */
void kiss_dec_resync(kiss_dec_t *d);

void kiss_dec_feed(kiss_dec_t *d, const uint8_t *bytes, size_t n);

/* FEND, cmd, escaped data, FEND into out; returns the length, or 0 if out_max is too small. */
size_t kiss_encode_cmd(uint8_t cmd, const uint8_t *data, size_t len, uint8_t *out, size_t out_max);

/* Data frame: kiss_encode_cmd with command byte port << 4 | 0. */
size_t kiss_encode(uint8_t port, const uint8_t *data, size_t len, uint8_t *out, size_t out_max);

#endif /* KISS_H */
