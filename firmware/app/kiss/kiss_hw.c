#include "kiss_hw.h"

#include <string.h>

#include "ax25_call.h"

#define STATS_VERSION 0x00u
#define STATS_GET     0x01u
#define STATS_RESET   0x02u

void kiss_hw_init(kiss_hw_t *h)
{
    memset(h, 0, sizeof *h);
}

static void reply(kiss_hw_t *h, uint8_t port, const uint8_t *d, size_t n)
{
    (void)kiss_reply_add(h->reply, port, d, n);
}

static void reply8(kiss_hw_t *h, uint8_t port, uint8_t sub, uint8_t v)
{
    const uint8_t d[2] = { sub, v };
    reply(h, port, d, sizeof d);
}

static void reply16(kiss_hw_t *h, uint8_t port, uint8_t sub, uint16_t v)
{
    const uint8_t d[3] = { sub, (uint8_t)(v >> 8), (uint8_t)v };
    reply(h, port, d, sizeof d);
}

static void reply_str(kiss_hw_t *h, uint8_t port, uint8_t sub, const char *s, size_t n)
{
    uint8_t d[1u + 32u];
    if (n > 32u) {
        n = 32u;
    }
    d[0] = sub;
    memcpy(&d[1], s, n);
    reply(h, port, d, 1u + n);
}

static void op_arg(kiss_hw_t *h, uint8_t port, kiss_hw_op_t o, uint16_t arg)
{
    if (!h->op(h->ctx, port, o, arg)) {
        h->ops_dropped++;
    }
}

static void op(kiss_hw_t *h, uint8_t port, kiss_hw_op_t o)
{
    op_arg(h, port, o, 0u);
}

static void reply_modem_type(kiss_hw_t *h, uint8_t port)
{
    const uint8_t d[3] = { KISS_HW_EXTENDED, KISS_HW_EXT_GET_MODEM_TYPE, h->set->hw.modem_type };
    reply(h, port, d, sizeof d);
}

static void reply_modem_types(kiss_hw_t *h, uint8_t port)
{
    const uint8_t d[6] = { KISS_HW_EXTENDED, KISS_HW_EXT_GET_MODEM_TYPES, KISS_HW_MODEM_1200,
                           KISS_HW_MODEM_300, KISS_HW_MODEM_9600, KISS_HW_MODEM_M17 };
    reply(h, port, d, sizeof d);
}

static void reply_m17_cfg(kiss_hw_t *h, uint8_t port)
{
    const tnc_hw_t *hw = &h->set->hw;
    const uint8_t d[4] = { KISS_HW_M17, KISS_HW_M17_GET, hw->m17_can, hw->m17_tx_invert };
    reply(h, port, d, sizeof d);
}

static void reply_fx25_cfg(kiss_hw_t *h, uint8_t port)
{
    const uint8_t d[3] = { KISS_HW_FX25, KISS_HW_FX25_GET, h->set->hw.fx25_mode };
    reply(h, port, d, sizeof d);
}

/* KISS parameter GETs 0x21..0x25 of the port. */
static void reply_param(kiss_hw_t *h, uint8_t port, uint8_t sub)
{
    const kiss_params_t *p = &h->set->kiss[port < KISS_PORTS ? port : 0u];
    const uint8_t v[5] = { p->txdelay, p->persist, p->slot_time, p->txtail, p->full_duplex };
    reply8(h, port, sub, v[sub - KISS_HW_GET_TXDELAY]);
}

static void get_all_values(kiss_hw_t *h, uint8_t port)
{
    const tnc_hw_t *hw = &h->set->hw;
    reply16(h, port, KISS_HW_GET_API_VERSION, KISS_HW_API_VERSION);
    reply_str(h, port, KISS_HW_GET_FIRMWARE_VERSION, KISS_HW_FW_VERSION,
              sizeof KISS_HW_FW_VERSION - 1u);
    reply_str(h, port, KISS_HW_GET_HARDWARE_VERSION, KISS_HW_HW_VERSION,
              sizeof KISS_HW_HW_VERSION - 1u);
    reply_str(h, port, KISS_HW_GET_SERIAL_NUMBER, h->serial, KISS_HW_SERIAL_LEN);
    reply16(h, port, KISS_HW_GET_OUTPUT_GAIN, hw->output_gain);
    reply8(h, port, KISS_HW_GET_OUTPUT_TWIST, hw->output_twist);
    reply16(h, port, KISS_HW_GET_INPUT_GAIN, hw->input_gain);
    reply8(h, port, KISS_HW_GET_INPUT_TWIST, (uint8_t)hw->input_twist);
    for (uint8_t sub = KISS_HW_GET_TXDELAY; sub <= KISS_HW_GET_DUPLEX; sub++) {
        reply_param(h, port, sub);
    }
    reply8(h, port, KISS_HW_GET_PTT_CHANNEL, hw->ptt_channel);
    reply8(h, port, KISS_HW_GET_PASSALL, hw->passall);
    reply16(h, port, KISS_HW_GET_CAPABILITIES, KISS_HW_CAPS);
    reply16(h, port, KISS_HW_GET_MIN_INPUT_GAIN, 0u);
    reply16(h, port, KISS_HW_GET_MAX_INPUT_GAIN, TNC_INPUT_GAIN_MAX);
    reply8(h, port, KISS_HW_GET_MIN_INPUT_TWIST, (uint8_t)(int8_t)TNC_INPUT_TWIST_MIN);
    reply8(h, port, KISS_HW_GET_MAX_INPUT_TWIST, (uint8_t)TNC_INPUT_TWIST_MAX);
    reply_modem_type(h, port);
    reply_modem_types(h, port);
}

typedef struct {
    kiss_hw_t *h;
    uint8_t port;
    size_t count;
    uint8_t d[2u + 5u * KISS_HW_STATS_PER_FRAME];
} stats_pack_t;

static void stats_emit(void *ctx, uint8_t id, uint32_t value)
{
    stats_pack_t *p = ctx;
    if (p->count == 0u) {
        p->d[0] = KISS_HW_STATS;
        p->d[1] = STATS_GET;
    }
    size_t off = 2u + 5u * p->count;
    p->d[off] = id;
    p->d[off + 1u] = (uint8_t)(value >> 24);
    p->d[off + 2u] = (uint8_t)(value >> 16);
    p->d[off + 3u] = (uint8_t)(value >> 8);
    p->d[off + 4u] = (uint8_t)value;
    p->count++;
    if (p->count == KISS_HW_STATS_PER_FRAME) {
        reply(p->h, p->port, p->d, 2u + 5u * p->count);
        p->count = 0u;
    }
}

static void send_stats(kiss_hw_t *h, uint8_t port)
{
    /* Stream records directly into one 202 B frame buffer on the stack: no static 80-record
     * staging array and no record count limit. */
    stats_pack_t p;
    p.h = h;
    p.port = port;
    p.count = 0u;
    h->stats(h->ctx, stats_emit, &p);
    if (p.count > 0u) {
        reply(h, port, p.d, 2u + 5u * p.count);
    } else {
        /* the host stops at a frame of fewer than 40 records: end a run of full frames (or no
         * records at all) with an empty one, instead of leaving it to wait for a timeout */
        p.d[0] = KISS_HW_STATS;
        p.d[1] = STATS_GET;
        reply(h, port, p.d, 2u);
    }
}

/* 0xC5: digipeater callsign. A rejected SET (bad text or an APRS path alias) leaves the stored call unchanged. */
static void digi_request(kiss_hw_t *h, uint8_t port, const uint8_t *d, size_t len)
{
    tnc_hw_t *hw = &h->set->hw;
    if (d[1] == KISS_HW_DIGI_GET_CALL) {
        char txt[9];
        size_t n = ax25_call_format(&hw->digi_call, txt, sizeof txt);
        uint8_t out[2u + sizeof txt];
        out[0] = KISS_HW_DIGI;
        out[1] = KISS_HW_DIGI_GET_CALL;
        memcpy(&out[2], txt, n);
        reply(h, port, out, 2u + n);
    } else if (d[1] == KISS_HW_DIGI_SET_CALL) {
        ax25_call_t c;
        bool ok = ax25_call_parse((const char *)&d[2], len - 2u, &c) && !ax25_call_is_alias(&c);
        if (ok) {
            hw->digi_call = c;
            if (h->digi_changed != NULL) {
                h->digi_changed(h->ctx);
            }
        }
        const uint8_t out[3] = { KISS_HW_DIGI, KISS_HW_DIGI_SET_CALL, ok ? 1u : 0u };
        reply(h, port, out, sizeof out);
    } else if (d[1] == KISS_HW_DIGI_GET_STATE) {
        const uint8_t out[3] = { KISS_HW_DIGI, KISS_HW_DIGI_GET_STATE, h->digi_jumper ? 1u : 0u };
        reply(h, port, out, sizeof out);
    } else if (d[1] == KISS_HW_DIGI_GET_ENABLE) {
        const uint8_t out[3] = { KISS_HW_DIGI, KISS_HW_DIGI_GET_ENABLE, hw->digi_enable ? 1u : 0u };
        reply(h, port, out, sizeof out);
    } else if (d[1] == KISS_HW_DIGI_SET_ENABLE) {
        if (len < 3u) {
            h->short_req++;
            return;
        }
        hw->digi_enable = d[2] != 0u ? 1u : 0u;
        if (h->digi_changed != NULL) {
            h->digi_changed(h->ctx);
        }
        const uint8_t out[3] = { KISS_HW_DIGI, KISS_HW_DIGI_SET_ENABLE, hw->digi_enable };
        reply(h, port, out, sizeof out);
    } else {
        h->unknown++;
    }
}

/* 0xCA: Bluetooth (BM78) status, enable toggle, and USB-CDC <-> UART bridge mode. */
static void bt_request(kiss_hw_t *h, uint8_t port, const uint8_t *d, size_t len)
{
    tnc_hw_t *hw = &h->set->hw;
    if (d[1] == KISS_HW_BT_STATUS) {
        const uint8_t out[6] = {
            KISS_HW_BT,
            KISS_HW_BT_STATUS,
            h->bt_present ? 1u : 0u,
            hw->bt_enable ? 1u : 0u,
            h->bt_connected ? 1u : 0u,
            h->bt_mode
        };
        reply(h, port, out, sizeof out);
    } else if (d[1] == KISS_HW_BT_SET_ENABLE) {
        if (len < 3u) {
            h->short_req++;
            return;
        }
        hw->bt_enable = d[2] != 0u ? 1u : 0u;
        const uint8_t out[3] = { KISS_HW_BT, KISS_HW_BT_SET_ENABLE, hw->bt_enable };
        reply(h, port, out, sizeof out);
        if (h->bt_set_enable != NULL) {
            h->bt_set_enable(h->ctx, hw->bt_enable != 0u);
        }
    } else if (d[1] == KISS_HW_BT_BRIDGE) {
        if (len < 3u) {
            h->short_req++;
            return;
        }
        uint8_t mode = d[2];
        bool ok = false;
        if (h->bt_bridge != NULL && h->req_src == 0u && h->bt_present &&
            (mode == 1u || mode == 2u || mode == 3u)) {
            ok = h->bt_bridge(h->ctx, mode, h->req_src);
        }
        const uint8_t out[4] = { KISS_HW_BT, KISS_HW_BT_BRIDGE, mode, ok ? 1u : 0u };
        reply(h, port, out, sizeof out);
    } else {
        h->unknown++;
    }
}

/* 0xC6: loopback test. START carries optional mode (0 or 1) and count (1..255); bad values get
 * the immediate refusal and no op. The result of an accepted start comes back via kiss_hw_result. */
static void loopback_request(kiss_hw_t *h, uint8_t port, const uint8_t *d, size_t len)
{
    if (d[1] == KISS_HW_LOOPBACK_START) {
        unsigned mode = len > 2u ? d[2] : 0u;
        unsigned count = len > 3u ? d[3] : 1u;
        if (mode > 1u || count == 0u) {
            const uint8_t out[8] = { KISS_HW_LOOPBACK, KISS_HW_LOOPBACK_START,
                                     KISS_HW_LOOPBACK_BAD_ARGS, 0, 0, 0, 0, 0 };
            reply(h, port, out, sizeof out);
        } else {
            op_arg(h, port, KISS_HW_OP_LOOPBACK_START, (uint16_t)(mode << 8 | count));
        }
    } else if (d[1] == KISS_HW_LOOPBACK_STOP) {
        op(h, port, KISS_HW_OP_LOOPBACK_STOP);
    } else {
        h->unknown++;
    }
}

/* Requests with an argument; false if it is missing. */
static bool request_with_arg(kiss_hw_t *h, uint8_t port, const uint8_t *d, size_t len)
{
    tnc_hw_t *hw = &h->set->hw;
    switch (d[0]) {
    case KISS_HW_SET_OUTPUT_GAIN:
    case KISS_HW_SET_INPUT_GAIN: {
        if (len < 3u) {
            return false;
        }
        uint16_t v = (uint16_t)((d[1] << 8) | d[2]);
        if (d[0] == KISS_HW_SET_OUTPUT_GAIN) {
            hw->output_gain = (uint8_t)(v > 255u ? 255u : v);
            reply16(h, port, KISS_HW_GET_OUTPUT_GAIN, hw->output_gain);
        } else {
            hw->input_gain = (uint8_t)(v > TNC_INPUT_GAIN_MAX ? TNC_INPUT_GAIN_MAX : v);
            reply16(h, port, KISS_HW_GET_INPUT_GAIN, hw->input_gain);
        }
        return true;
    }
    case KISS_HW_SET_INPUT_TWIST:
        if (len < 2u) {
            return false;
        }
        hw->input_twist = (int8_t)d[1];
        tnc_hw_clamp(hw);
        reply8(h, port, KISS_HW_GET_INPUT_TWIST, (uint8_t)hw->input_twist);
        return true;
    case KISS_HW_SET_OUTPUT_TWIST:
        if (len < 2u) {
            return false;
        }
        hw->output_twist = d[1];
        tnc_hw_clamp(hw);
        reply8(h, port, KISS_HW_GET_OUTPUT_TWIST, hw->output_twist);
        return true;
    case KISS_HW_SET_PTT_CHANNEL:
        if (len < 2u) {
            return false;
        }
        hw->ptt_channel = d[1] != 0u ? TNC_PTT_MULTIPLEX : TNC_PTT_SIMPLEX; /* no reply, as TNC3 */
        return true;
    case KISS_HW_SET_PASSALL:
        if (len < 2u) {
            return false;
        }
        hw->passall = d[1] != 0u;
        reply8(h, port, KISS_HW_GET_PASSALL, hw->passall);
        return true;
    case KISS_HW_EXTENDED:
        if (len < 2u) {
            return false;
        }
        if (d[1] == KISS_HW_EXT_GET_MODEM_TYPE) {
            reply_modem_type(h, port);
        } else if (d[1] == KISS_HW_EXT_SET_MODEM_TYPE) {
            if (len < 3u) {
                return false;
            }
            if (d[2] == TNC_MODEM_1200 || d[2] == TNC_MODEM_300 || d[2] == TNC_MODEM_9600 ||
                d[2] == TNC_MODEM_M17) {
                hw->modem_type = d[2];
            }
            reply_modem_type(h, port);
        } else if (d[1] == KISS_HW_EXT_GET_MODEM_TYPES) {
            reply_modem_types(h, port);
        } else {
            h->unknown++;
        }
        return true;
    case KISS_HW_DIGI:
        if (len < 2u) {
            return false;
        }
        digi_request(h, port, d, len);
        return true;
    case KISS_HW_BT:
        if (len < 2u) {
            return false;
        }
        bt_request(h, port, d, len);
        return true;
    case KISS_HW_LOOPBACK:
        if (len < 2u) {
            return false;
        }
        loopback_request(h, port, d, len);
        return true;
    case KISS_HW_BOOT:
        if (len < 2u) {
            return false;
        }
        if (d[1] == KISS_HW_BOOT_ENTER && h->enter_boot != NULL) {
            const uint8_t out[2] = { KISS_HW_BOOT, KISS_HW_BOOT_ENTER };
            reply(h, port, out, sizeof out);
            h->enter_boot(h->ctx);
        } else {
            h->unknown++;
        }
        return true;
    case KISS_HW_METER:
        if (len < 2u) {
            return false;
        }
        if (d[1] <= KISS_HW_METER_GET) {
            op_arg(h, port, KISS_HW_OP_METER, d[1]);
        } else {
            h->unknown++;
        }
        return true;
    case KISS_HW_M17:
        if (len < 2u) {
            return false;
        }
        if (d[1] == KISS_HW_M17_GET) {
            reply_m17_cfg(h, port);
        } else if (d[1] == KISS_HW_M17_SET) {
            if (len < 4u) {
                return false;
            }
            hw->m17_can = d[2];
            hw->m17_tx_invert = d[3];
            tnc_hw_clamp(hw);
            reply_m17_cfg(h, port);
        } else {
            h->unknown++;
        }
        return true;
    case KISS_HW_FX25:
        if (len < 2u) {
            return false;
        }
        if (d[1] == KISS_HW_FX25_GET) {
            reply_fx25_cfg(h, port);
        } else if (d[1] == KISS_HW_FX25_SET) {
            if (len < 3u) {
                return false;
            }
            hw->fx25_mode = d[2];
            tnc_hw_clamp(hw);
            reply_fx25_cfg(h, port);
        } else {
            h->unknown++;
        }
        return true;
    case KISS_HW_STATS:
        if (len < 2u) {
            return false;
        }
        if (d[1] == STATS_VERSION) {
            const uint8_t v[3] = { KISS_HW_STATS, STATS_VERSION, KISS_HW_STATS_VERSION };
            reply(h, port, v, sizeof v);
        } else if (d[1] == STATS_GET) {
            send_stats(h, port);
        } else if (d[1] == STATS_RESET) {
            h->stats_reset(h->ctx);
            const uint8_t v[2] = { KISS_HW_STATS, STATS_RESET };
            reply(h, port, v, sizeof v);
        } else {
            h->unknown++;
        }
        return true;
    default:
        h->unknown++;
        return true;
    }
}

void kiss_hw_request(kiss_hw_t *h, uint8_t port, const uint8_t *data, size_t len)
{
    if (len == 0u) {
        h->short_req++;
        return;
    }
    if (h->streaming) { /* any request ends a stream, as on TNC3; retried until queued */
        if (h->op(h->ctx, port, KISS_HW_OP_LEVEL_STOP, 0u)) {
            h->streaming = false;
        } else {
            h->ops_dropped++;
        }
    }
    const tnc_hw_t *hw = &h->set->hw;
    uint8_t sub = data[0];
    switch (sub) {
    case KISS_HW_SAVE:
    case KISS_HW_SAVE_EEPROM_SETTINGS:
        op(h, port, KISS_HW_OP_SAVE);
        break;
    case KISS_HW_POLL_INPUT_LEVEL:
        reply8(h, port, KISS_HW_POLL_INPUT_LEVEL, 0u);
        op(h, port, KISS_HW_OP_LEVEL_POLL);
        break;
    case KISS_HW_STREAM_INPUT_LEVEL:
        h->streaming = true;
        op(h, port, KISS_HW_OP_LEVEL_STREAM);
        break;
    case KISS_HW_SEND_MARK:
        op(h, port, KISS_HW_OP_TONE_MARK);
        break;
    case KISS_HW_SEND_SPACE:
        op(h, port, KISS_HW_OP_TONE_SPACE);
        break;
    case KISS_HW_SEND_BOTH:
        op(h, port, KISS_HW_OP_TONE_BOTH);
        break;
    case KISS_HW_STOP_TX:
        op(h, port, KISS_HW_OP_TONE_STOP);
        break;
    case KISS_HW_RESET:
        op(h, port, KISS_HW_OP_RESET);
        break;
    case KISS_HW_ADJUST_INPUT_LEVELS:
        op(h, port, KISS_HW_OP_ADJUST);
        break;
    case KISS_HW_POLL_INPUT_TWIST:
        op(h, port, KISS_HW_OP_TWIST_POLL);
        break;
    case KISS_HW_GET_OUTPUT_GAIN:
        reply16(h, port, sub, hw->output_gain);
        break;
    case KISS_HW_GET_INPUT_GAIN:
        reply16(h, port, sub, hw->input_gain);
        break;
    case KISS_HW_GET_INPUT_TWIST:
        reply8(h, port, sub, (uint8_t)hw->input_twist);
        break;
    case KISS_HW_GET_OUTPUT_TWIST:
        reply8(h, port, sub, hw->output_twist);
        break;
    case KISS_HW_GET_TXDELAY:
    case KISS_HW_GET_PERSIST:
    case KISS_HW_GET_TIMESLOT:
    case KISS_HW_GET_TXTAIL:
    case KISS_HW_GET_DUPLEX:
        reply_param(h, port, sub);
        break;
    case KISS_HW_GET_FIRMWARE_VERSION:
        reply_str(h, port, sub, KISS_HW_FW_VERSION, sizeof KISS_HW_FW_VERSION - 1u);
        break;
    case KISS_HW_GET_HARDWARE_VERSION:
        reply_str(h, port, sub, KISS_HW_HW_VERSION, sizeof KISS_HW_HW_VERSION - 1u);
        break;
    case KISS_HW_GET_SERIAL_NUMBER:
        reply_str(h, port, sub, h->serial, KISS_HW_SERIAL_LEN);
        break;
    case KISS_HW_GET_PTT_CHANNEL:
        reply8(h, port, sub, hw->ptt_channel);
        break;
    case KISS_HW_GET_PASSALL:
        reply8(h, port, sub, hw->passall);
        break;
    case KISS_HW_GET_CAPABILITIES:
        reply16(h, port, sub, KISS_HW_CAPS);
        break;
    case KISS_HW_GET_API_VERSION:
        reply16(h, port, sub, KISS_HW_API_VERSION);
        break;
    case KISS_HW_GET_MIN_INPUT_GAIN:
        reply16(h, port, sub, 0u);
        break;
    case KISS_HW_GET_MAX_INPUT_GAIN:
        reply16(h, port, sub, TNC_INPUT_GAIN_MAX);
        break;
    case KISS_HW_GET_MIN_INPUT_TWIST:
        reply8(h, port, sub, (uint8_t)(int8_t)TNC_INPUT_TWIST_MIN);
        break;
    case KISS_HW_GET_MAX_INPUT_TWIST:
        reply8(h, port, sub, (uint8_t)TNC_INPUT_TWIST_MAX);
        break;
    case KISS_HW_GET_ALL_VALUES:
        get_all_values(h, port);
        break;
    default:
        if (!request_with_arg(h, port, data, len)) {
            h->short_req++;
        }
        break;
    }
}

void kiss_hw_result(kiss_hw_t *h, uint8_t port, kiss_hw_res_t res, const uint8_t *data,
                    size_t len)
{
    switch (res) {
    case KISS_HW_RES_LEVEL:
        if (len == 8u) {
            uint8_t d[9];
            d[0] = KISS_HW_POLL_INPUT_LEVEL;
            memcpy(&d[1], data, 8u);
            reply(h, port, d, sizeof d);
        }
        break;
    case KISS_HW_RES_TWIST:
        if (len == 4u) {
            uint8_t d[5];
            d[0] = KISS_HW_POLL_INPUT_TWIST;
            memcpy(&d[1], data, 4u);
            reply(h, port, d, sizeof d);
        }
        break;
    case KISS_HW_RES_ADJUST:
        if (len == 1u) {
            h->set->hw.input_gain = data[0] > TNC_INPUT_GAIN_MAX ? TNC_INPUT_GAIN_MAX : data[0];
            reply16(h, port, KISS_HW_GET_INPUT_GAIN, h->set->hw.input_gain);
            op(h, port, KISS_HW_OP_SAVE); /* as TNC3: auto-adjust saves */
        }
        break;
    case KISS_HW_RES_SAVE:
        if (len == 1u && data[0] != 0u) {
            const uint8_t d[2] = { KISS_HW_OK, KISS_HW_SAVE_EEPROM_SETTINGS };
            reply(h, port, d, sizeof d);
        }
        break;
    case KISS_HW_RES_LOOPBACK:
        if (len == 6u) {
            uint8_t d[8];
            d[0] = KISS_HW_LOOPBACK;
            d[1] = KISS_HW_LOOPBACK_START;
            memcpy(&d[2], data, 6u);
            reply(h, port, d, sizeof d);
        }
        break;
    case KISS_HW_RES_METER:
        if (len == 2u) {
            const uint8_t d[3] = { KISS_HW_METER, data[0], data[1] };
            reply(h, port, d, sizeof d);
        }
        break;
    case KISS_HW_RES_COUNT:
        break;
    }
}
