/*
 * TNC settings kept in flash (HAL-free): the KISS parameters of port 0 and the Mobilinkd
 * TNC3 style hardware settings, and their fixed-size flash record.
 *
 * Record (64 bytes, little-endian): magic 'K' 'S', format version 2, reserved 0, sequence u32,
 * KISS params of port 0 (bytes 8..12), reserved legacy port 1 bytes (13..17, zeroed/ignored),
 * input_gain, input_twist, output_gain, output_twist, passall (bytes 18..22), ptt_channel (23),
 * digipeater callsign chars (24..29) and SSID (30), modem_type (31: 1 = 1200, 2 = 300; 0 in
 * legacy v2 records defaults to 1200), zero padding, CRC-16 (crc16_fcs over bytes 0..61) in
 * bytes 62..63. Version 1 records are rejected.
 */
#ifndef TNC_SETTINGS_H
#define TNC_SETTINGS_H

#include <stdbool.h>
#include <stdint.h>

#include "ax25_call.h"
#include "kiss.h"

#define TNC_INPUT_GAIN_MAX   4u   /* PGA steps -1, -3, -7, -15, -31 */
#define TNC_INPUT_TWIST_MIN  (-3)
#define TNC_INPUT_TWIST_MAX  9
#define TNC_OUTPUT_TWIST_MAX 100u
#define TNC_PTT_SIMPLEX      0u
#define TNC_PTT_MULTIPLEX    1u
#define TNC_MODEM_1200       1u
#define TNC_MODEM_300        2u
#define TNC_MODEM_9600       3u
#define TNC_MODEM_M17        4u
#define TNC_M17_CAN_MAX      15u
#define TNC_FX25_OFF         0u
#define TNC_FX25_16          1u
#define TNC_FX25_32          2u
#define TNC_FX25_64          3u
#define TNC_FX25_AUTO        4u
#define TNC_FX25_MAX         4u

typedef struct {
    uint8_t input_gain;   /* 0..4, default 0 */
    int8_t input_twist;   /* -3..9 dB, default 0 */
    uint8_t output_gain;  /* 0..255, default 255 */
    uint8_t output_twist; /* 0..100, default 50 */
    uint8_t passall;      /* 0/1, default 0 */
    uint8_t ptt_channel;  /* 0 simplex, 1 multiplex, default 0 */
    uint8_t modem_type;    /* TNC_MODEM_1200..TNC_MODEM_M17, default 1200 */
    uint8_t m17_can;       /* M17 Channel Access Number 0..15, default 0 */
    uint8_t m17_tx_invert; /* M17 4FSK TX polarity invert 0/1, default 0 */
    uint8_t digi_enable;   /* software digipeater enable 0/1, default 0 */
    uint8_t bt_enable;     /* Bluetooth power/enable 0/1, default 1 (stored inverted in flash) */
    uint8_t fx25_mode;     /* TNC_FX25_OFF..TNC_FX25_AUTO, default OFF (byte 36 in flash) */
    ax25_call_t digi_call; /* digipeater callsign, default none */
} tnc_hw_t;

typedef struct {
    kiss_params_t kiss[KISS_PORTS];
    tnc_hw_t hw;
} tnc_settings_t;

#define TNC_REC_SIZE 64u

void tnc_settings_defaults(tnc_settings_t *s);

/* Clamp every field to its range (passall and ptt_channel to 0/1, an invalid callsign to none). */
void tnc_hw_clamp(tnc_hw_t *hw);

void tnc_rec_encode(const tnc_settings_t *s, uint32_t seq, uint8_t out[TNC_REC_SIZE]);

/* False on a bad magic, version or CRC; hw fields are clamped. */
bool tnc_rec_decode(const uint8_t in[TNC_REC_SIZE], tnc_settings_t *s, uint32_t *seq);

/* All bytes 0xFF (an erased flash slot). */
bool tnc_rec_erased(const uint8_t in[TNC_REC_SIZE]);

#endif /* TNC_SETTINGS_H */
