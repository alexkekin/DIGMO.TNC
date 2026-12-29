/*
 * KISS SetHardware dispatcher (HAL-free): the Mobilinkd TNC3 hardware protocol plus our own
 * statistics prefix 0xC4. Request = data of a SetHardware frame (sub byte first); replies are
 * appended to a kiss_reply_t on the request's port, 16-bit values big-endian. Settings live in
 * the caller's tnc_settings_t; anything that needs the audio path (tones, level, twist, auto
 * gain, receiver reset, save) is handed to the modem task as an op, and its result comes back
 * through kiss_hw_result. Battery, USB power, Bluetooth, datetime, MAC, error message and
 * unknown subcommands get no reply (counted).
 */
#ifndef KISS_HW_H
#define KISS_HW_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "kiss_reply.h"
#include "tnc_settings.h"

#define KISS_HW_API_VERSION 0x0201u
#define KISS_HW_CAPS        0x0806u /* EEPROM_SAVE | ADJUST_INPUT | FIRMWARE_VERSION */
#define KISS_HW_FW_VERSION  "2.4.0"
#define KISS_HW_HW_VERSION  "DIGMO.TNC.V.1.0"
#define KISS_HW_SERIAL_LEN  24u
#define KISS_HW_STATS_PER_FRAME 40u
#define KISS_HW_STATS_MAX       (3u * KISS_HW_STATS_PER_FRAME) /* records per GET_STATS */
#define KISS_HW_STATS_VERSION   1u

/* Subcommands (TNC3 numbering). */
enum {
    KISS_HW_SAVE = 0x00,
    KISS_HW_SET_OUTPUT_GAIN = 0x01,
    KISS_HW_SET_INPUT_GAIN = 0x02,
    KISS_HW_POLL_INPUT_LEVEL = 0x04,
    KISS_HW_STREAM_INPUT_LEVEL = 0x05,
    KISS_HW_SEND_MARK = 0x07,
    KISS_HW_SEND_SPACE = 0x08,
    KISS_HW_SEND_BOTH = 0x09,
    KISS_HW_STOP_TX = 0x0A,
    KISS_HW_RESET = 0x0B,
    KISS_HW_GET_OUTPUT_GAIN = 0x0C,
    KISS_HW_GET_INPUT_GAIN = 0x0D,
    KISS_HW_SET_INPUT_TWIST = 0x18,
    KISS_HW_GET_INPUT_TWIST = 0x19,
    KISS_HW_SET_OUTPUT_TWIST = 0x1A,
    KISS_HW_GET_OUTPUT_TWIST = 0x1B,
    KISS_HW_OK = 0x20,
    KISS_HW_GET_TXDELAY = 0x21,
    KISS_HW_GET_PERSIST = 0x22,
    KISS_HW_GET_TIMESLOT = 0x23,
    KISS_HW_GET_TXTAIL = 0x24,
    KISS_HW_GET_DUPLEX = 0x25,
    KISS_HW_GET_FIRMWARE_VERSION = 0x28,
    KISS_HW_GET_HARDWARE_VERSION = 0x29,
    KISS_HW_SAVE_EEPROM_SETTINGS = 0x2A,
    KISS_HW_ADJUST_INPUT_LEVELS = 0x2B,
    KISS_HW_POLL_INPUT_TWIST = 0x2C,
    KISS_HW_GET_SERIAL_NUMBER = 0x2F,
    KISS_HW_SET_PTT_CHANNEL = 0x4F,
    KISS_HW_GET_PTT_CHANNEL = 0x50,
    KISS_HW_SET_PASSALL = 0x51,
    KISS_HW_GET_PASSALL = 0x52,
    KISS_HW_GET_MIN_INPUT_TWIST = 0x79,
    KISS_HW_GET_MAX_INPUT_TWIST = 0x7A,
    KISS_HW_GET_API_VERSION = 0x7B,
    KISS_HW_GET_MIN_INPUT_GAIN = 0x7C,
    KISS_HW_GET_MAX_INPUT_GAIN = 0x7D,
    KISS_HW_GET_CAPABILITIES = 0x7E,
    KISS_HW_GET_ALL_VALUES = 0x7F,
    KISS_HW_EXTENDED = 0xC1,     /* Mobilinkd extended: 81 get type, 82 set type, 83 types */
    KISS_HW_STATS = 0xC4,        /* ours: 00 version, 01 get, 02 reset */
    KISS_HW_DIGI = 0xC5,         /* ours: 01 get call, 02 set call, 03 get state, 04 get enable, 05 set enable */
    KISS_HW_LOOPBACK = 0xC6,     /* ours: 01 start [mode [count]], 02 stop */
    KISS_HW_BOOT = 0xC7,         /* ours: 01 enter the bootloader */
    KISS_HW_METER = 0xC8,        /* ours: 00 stop, 01 start, 02 get */
    KISS_HW_M17 = 0xC9,          /* ours: 01 get, 02 set <can> <tx_invert> */
    KISS_HW_BT = 0xCA,           /* ours: 01 status, 02 set enable, 03 bridge <1=app,2=eeprom,3=flash> */
    KISS_HW_FX25 = 0xCB          /* ours: 01 get, 02 set <mode: 0=off,1=16,2=32,3=64,4=auto> */
};

/* Mobilinkd extended (0xC1) subcommands and modem types. */
enum {
    KISS_HW_MODEM_1200 = TNC_MODEM_1200,
    KISS_HW_MODEM_300 = TNC_MODEM_300,
    KISS_HW_MODEM_9600 = TNC_MODEM_9600,
    KISS_HW_MODEM_M17 = TNC_MODEM_M17
};
enum {
    KISS_HW_EXT_GET_MODEM_TYPE = 0x81,
    KISS_HW_EXT_SET_MODEM_TYPE = 0x82,
    KISS_HW_EXT_GET_MODEM_TYPES = 0x83
};

/* KISS_HW_M17 subcommands. */
enum {
    KISS_HW_M17_GET = 0x01, /* reply: C9 01 <can> <tx_invert> */
    KISS_HW_M17_SET = 0x02  /* C9 02 <can> <tx_invert>; reply: C9 01 <can> <tx_invert> */
};

/* KISS_HW_FX25 subcommands. */
enum {
    KISS_HW_FX25_GET = 0x01, /* reply: CB 01 <mode> */
    KISS_HW_FX25_SET = 0x02  /* CB 02 <mode>; reply: CB 01 <mode> */
};

/* KISS_HW_METER subcommands and status bytes. */
enum {
    KISS_HW_METER_STOP = 0x00,
    KISS_HW_METER_START = 0x01,
    KISS_HW_METER_GET = 0x02
};
enum {
    KISS_HW_METER_OFF = 0x00,
    KISS_HW_METER_ON = 0x01,
    KISS_HW_METER_BUSY = 0x02
};

/* KISS_HW_BOOT subcommands. Reply C7 01, then enter_boot() runs (not routed through op: also works in safe mode). */
enum {
    KISS_HW_BOOT_ENTER = 0x01
};

/* KISS_HW_LOOPBACK subcommands. Start arguments default to mode 0, count 1; mode > 1 or count 0
 * is refused at once with a status-3 reply (status values as in app/modem/loopback.h). */
enum {
    KISS_HW_LOOPBACK_START = 0x01, /* reply (from the modem): C6 01 <6 result bytes> */
    KISS_HW_LOOPBACK_STOP = 0x02
};
#define KISS_HW_LOOPBACK_BAD_ARGS 3u /* status byte of the immediate refusal */

/* KISS_HW_DIGI subcommands. */
enum {
    KISS_HW_DIGI_GET_CALL = 0x01,   /* reply: C5 01 <ascii call, empty = none> */
    KISS_HW_DIGI_SET_CALL = 0x02,   /* C5 02 <ascii call>; reply C5 02 01 ok, 00 rejected */
    KISS_HW_DIGI_GET_STATE = 0x03,  /* reply: C5 03 <1 = digi active> */
    KISS_HW_DIGI_GET_ENABLE = 0x04, /* reply: C5 04 <0|1> */
    KISS_HW_DIGI_SET_ENABLE = 0x05  /* C5 05 <0|1>; reply C5 05 <0|1> */
};

/* KISS_HW_BT subcommands. */
enum {
    KISS_HW_BT_STATUS = 0x01,     /* reply: CA 01 <present> <enable> <connected> <mode> */
    KISS_HW_BT_SET_ENABLE = 0x02, /* CA 02 <0|1>; reply CA 02 <0|1> */
    KISS_HW_BT_BRIDGE = 0x03      /* CA 03 <1=app|2=eeprom|3=flash>; reply CA 03 <mode> <ok> */
};

typedef enum {
    KISS_HW_OP_TONE_MARK,
    KISS_HW_OP_TONE_SPACE,
    KISS_HW_OP_TONE_BOTH,
    KISS_HW_OP_TONE_STOP,
    KISS_HW_OP_LEVEL_POLL,
    KISS_HW_OP_LEVEL_STREAM,
    KISS_HW_OP_LEVEL_STOP,
    KISS_HW_OP_TWIST_POLL,
    KISS_HW_OP_ADJUST,
    KISS_HW_OP_RESET,
    KISS_HW_OP_SAVE,
    KISS_HW_OP_LOOPBACK_START, /* arg = mode << 8 | count */
    KISS_HW_OP_LOOPBACK_STOP,
    KISS_HW_OP_METER           /* arg = 0 stop, 1 start, 2 get (reply), 3 toggle (button, silent) */
} kiss_hw_op_t;

typedef enum {
    KISS_HW_RES_LEVEL,  /* 8 bytes: Vpp, Vavg, Vmin, Vmax (u16 BE) */
    KISS_HW_RES_TWIST,  /* 4 bytes: mark, space (i16 BE, dB * 256) */
    KISS_HW_RES_ADJUST, /* 1 byte: new input gain step */
    KISS_HW_RES_SAVE,   /* 1 byte: 1 ok, 0 failed */
    KISS_HW_RES_LOOPBACK, /* 6 bytes: loopback result (status first) */
    KISS_HW_RES_METER,    /* 2 bytes: sub, status */
    KISS_HW_RES_COUNT
} kiss_hw_res_t;

typedef struct {
    uint8_t id;
    uint32_t value;
} tnc_stat_t;

typedef void (*tnc_stat_emit_fn)(void *emit_ctx, uint8_t id, uint32_t value);

typedef struct {
    tnc_settings_t *set; /* io-owned; kiss[] must mirror the decoder's params */
    kiss_reply_t *reply;
    /* arg = mode << 8 | count for LOOPBACK_START, 0 otherwise; false = op queue full */
    bool (*op)(void *ctx, uint8_t port, kiss_hw_op_t op, uint16_t arg);
    void (*stats)(void *ctx, tnc_stat_emit_fn emit, void *emit_ctx);
    void (*stats_reset)(void *ctx);
    void (*enter_boot)(void *ctx); /* 0xC7 after the reply is queued; NULL = unknown */
    void (*digi_changed)(void *ctx); /* called after 0xC5 changes digi_call/digi_enable */
    void (*bt_set_enable)(void *ctx, bool enable); /* called after 0xCA 02 */
    bool (*bt_bridge)(void *ctx, uint8_t mode, uint8_t src); /* 0xCA 03; false = refused */
    void *ctx;
    const char *serial; /* KISS_HW_SERIAL_LEN hex chars */
    bool streaming;     /* input level stream running */
    bool digi_jumper;   /* true when digipeater is currently active; filled by io */
    uint8_t req_src;    /* requesting link (0 = USB, 1 = BT) set by io before kiss_hw_request */
    bool bt_present;    /* filled by io from boot auto-detect */
    bool bt_connected;  /* filled by io from PB4 (BT_STATUS) */
    uint8_t bt_mode;    /* bm78_mode_t: 0=off, 1=app, 2=eeprom, 3=flash */
    uint32_t unknown, short_req, ops_dropped;
} kiss_hw_t;

/* Counters 0, not streaming; the caller fills the pointers afterwards. */
void kiss_hw_init(kiss_hw_t *h);

void kiss_hw_request(kiss_hw_t *h, uint8_t port, const uint8_t *data, size_t len);

void kiss_hw_result(kiss_hw_t *h, uint8_t port, kiss_hw_res_t res, const uint8_t *data,
                    size_t len);

#endif /* KISS_HW_H */
