#include "tnc_settings.h"

#include <string.h>

#include "crc16.h"

#define MAGIC0  0x4Bu /* 'K' */
#define MAGIC1  0x53u /* 'S' */
#define VERSION 2u
#define CRC_OFF 62u

void tnc_settings_defaults(tnc_settings_t *s)
{
    for (unsigned p = 0; p < KISS_PORTS; p++) {
        s->kiss[p] = (kiss_params_t)KISS_PARAMS_DEFAULT;
    }
    s->hw.input_gain = 0u;
    s->hw.input_twist = 0;
    s->hw.output_gain = 255u;
    s->hw.output_twist = 50u;
    s->hw.passall = 0u;
    s->hw.ptt_channel = TNC_PTT_SIMPLEX;
    s->hw.modem_type = TNC_MODEM_1200;
    s->hw.m17_can = 0u;
    s->hw.m17_tx_invert = 0u;
    s->hw.digi_enable = 0u;
    s->hw.bt_enable = 1u;
    s->hw.fx25_mode = TNC_FX25_OFF;
    memset(&s->hw.digi_call, 0, sizeof s->hw.digi_call);
}

void tnc_hw_clamp(tnc_hw_t *hw)
{
    if (hw->input_gain > TNC_INPUT_GAIN_MAX) {
        hw->input_gain = TNC_INPUT_GAIN_MAX;
    }
    if (hw->input_twist < TNC_INPUT_TWIST_MIN) {
        hw->input_twist = TNC_INPUT_TWIST_MIN;
    } else if (hw->input_twist > TNC_INPUT_TWIST_MAX) {
        hw->input_twist = TNC_INPUT_TWIST_MAX;
    }
    if (hw->output_twist > TNC_OUTPUT_TWIST_MAX) {
        hw->output_twist = TNC_OUTPUT_TWIST_MAX;
    }
    hw->passall = hw->passall != 0u;
    hw->ptt_channel = hw->ptt_channel != 0u ? TNC_PTT_MULTIPLEX : TNC_PTT_SIMPLEX;
    if (hw->modem_type != TNC_MODEM_1200 && hw->modem_type != TNC_MODEM_300 &&
        hw->modem_type != TNC_MODEM_9600 && hw->modem_type != TNC_MODEM_M17) {
        hw->modem_type = TNC_MODEM_1200;
    }
    if (hw->m17_can > TNC_M17_CAN_MAX) {
        hw->m17_can = TNC_M17_CAN_MAX;
    }
    hw->m17_tx_invert = hw->m17_tx_invert != 0u;
    hw->digi_enable = hw->digi_enable != 0u;
    hw->bt_enable = hw->bt_enable != 0u;
    if (hw->fx25_mode > TNC_FX25_MAX) {
        hw->fx25_mode = TNC_FX25_OFF;
    }
    if (!ax25_call_valid(&hw->digi_call)) {
        memset(&hw->digi_call, 0, sizeof hw->digi_call);
    }
}

void tnc_rec_encode(const tnc_settings_t *s, uint32_t seq, uint8_t out[TNC_REC_SIZE])
{
    memset(out, 0, TNC_REC_SIZE);
    out[0] = MAGIC0;
    out[1] = MAGIC1;
    out[2] = VERSION;
    for (unsigned i = 0; i < 4u; i++) {
        out[4u + i] = (uint8_t)(seq >> (8u * i));
    }
    uint8_t *p = &out[8];
    *p++ = s->kiss[0].txdelay;
    *p++ = s->kiss[0].persist;
    *p++ = s->kiss[0].slot_time;
    *p++ = s->kiss[0].txtail;
    *p++ = s->kiss[0].full_duplex;
    p += 5u; /* bytes 13..17: legacy port 1 (kept zero for v2 layout compatibility) */
    *p++ = s->hw.input_gain;
    *p++ = (uint8_t)s->hw.input_twist;
    *p++ = s->hw.output_gain;
    *p++ = s->hw.output_twist;
    *p++ = s->hw.passall;
    *p++ = s->hw.ptt_channel;
    memcpy(p, s->hw.digi_call.call, 6);
    p += 6;
    *p++ = s->hw.digi_call.ssid;
    *p++ = s->hw.modem_type;
    *p++ = s->hw.m17_can;
    *p++ = s->hw.m17_tx_invert;
    *p++ = s->hw.digi_enable;
    *p++ = s->hw.bt_enable ? 0u : 1u; /* byte 35: bt_disable (0 = enabled by default for legacy v2) */
    *p++ = s->hw.fx25_mode;           /* byte 36: fx25_mode (0 = off for legacy v2) */
    uint16_t c = crc16_fcs(out, CRC_OFF);
    out[CRC_OFF] = (uint8_t)c;
    out[CRC_OFF + 1u] = (uint8_t)(c >> 8);
}

bool tnc_rec_decode(const uint8_t in[TNC_REC_SIZE], tnc_settings_t *s, uint32_t *seq)
{
    if (in[0] != MAGIC0 || in[1] != MAGIC1 || in[2] != VERSION) {
        return false;
    }
    uint16_t c = crc16_fcs(in, CRC_OFF);
    if (in[CRC_OFF] != (uint8_t)c || in[CRC_OFF + 1u] != (uint8_t)(c >> 8)) {
        return false;
    }
    uint32_t q = 0;
    for (unsigned i = 0; i < 4u; i++) {
        q |= (uint32_t)in[4u + i] << (8u * i);
    }
    *seq = q;
    const uint8_t *p = &in[8];
    s->kiss[0].txdelay = *p++;
    s->kiss[0].persist = *p++;
    s->kiss[0].slot_time = *p++;
    s->kiss[0].txtail = *p++;
    s->kiss[0].full_duplex = *p++;
    p += 5u; /* bytes 13..17: legacy port 1 (ignored) */
    s->hw.input_gain = *p++;
    s->hw.input_twist = (int8_t)*p++;
    s->hw.output_gain = *p++;
    s->hw.output_twist = *p++;
    s->hw.passall = *p++;
    s->hw.ptt_channel = *p++;
    memcpy(s->hw.digi_call.call, p, 6);
    p += 6;
    s->hw.digi_call.ssid = *p++;
    s->hw.modem_type = *p++;
    s->hw.m17_can = *p++;
    s->hw.m17_tx_invert = *p++;
    s->hw.digi_enable = *p++;
    s->hw.bt_enable = (*p++ == 0u) ? 1u : 0u; /* byte 35: bt_disable */
    s->hw.fx25_mode = *p++;                   /* byte 36: fx25_mode */
    tnc_hw_clamp(&s->hw);
    return true;
}

bool tnc_rec_erased(const uint8_t in[TNC_REC_SIZE])
{
    for (unsigned i = 0; i < TNC_REC_SIZE; i++) {
        if (in[i] != 0xFFu) {
            return false;
        }
    }
    return true;
}
