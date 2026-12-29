/* PC unit tests for app/kiss/tnc_settings. */
#include "tnc_settings.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ax25_call.h"
#include "crc16.h"

static int g_failures;

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            printf("%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond);  \
            g_failures++;                                                    \
        }                                                                    \
    } while (0)

static void sample(tnc_settings_t *s)
{
    tnc_settings_defaults(s);
    s->kiss[0] = (kiss_params_t){ 30u, 128u, 5u, 2u, 1u };
    s->hw.input_gain = 3u;
    s->hw.input_twist = -2;
    s->hw.output_gain = 180u;
    s->hw.output_twist = 60u;
    s->hw.passall = 1u;
    s->hw.ptt_channel = TNC_PTT_MULTIPLEX;
    s->hw.modem_type = TNC_MODEM_300;
    s->hw.m17_can = 7u;
    s->hw.m17_tx_invert = 1u;
    s->hw.digi_enable = 1u;
    s->hw.bt_enable = 0u;
    CHECK(ax25_call_parse("N0CALL-7", 8, &s->hw.digi_call));
}

static bool equal(const tnc_settings_t *a, const tnc_settings_t *b)
{
    for (unsigned p = 0; p < KISS_PORTS; p++) {
        const kiss_params_t *x = &a->kiss[p], *y = &b->kiss[p];
        if (x->txdelay != y->txdelay || x->persist != y->persist ||
            x->slot_time != y->slot_time || x->txtail != y->txtail ||
            x->full_duplex != y->full_duplex) {
            return false;
        }
    }
    return a->hw.input_gain == b->hw.input_gain && a->hw.input_twist == b->hw.input_twist &&
           a->hw.output_gain == b->hw.output_gain && a->hw.output_twist == b->hw.output_twist &&
           a->hw.passall == b->hw.passall &&
           a->hw.ptt_channel == b->hw.ptt_channel &&
           a->hw.modem_type == b->hw.modem_type &&
           a->hw.m17_can == b->hw.m17_can &&
           a->hw.m17_tx_invert == b->hw.m17_tx_invert &&
           a->hw.digi_enable == b->hw.digi_enable &&
           a->hw.bt_enable == b->hw.bt_enable &&
           memcmp(&a->hw.digi_call, &b->hw.digi_call, sizeof a->hw.digi_call) == 0;
}

/* Rewrite the CRC after editing a record (bytes 0..61, CRC little-endian in 62..63). */
static void fix_crc(uint8_t r[TNC_REC_SIZE])
{
    uint16_t c = crc16_fcs(r, 62u);
    r[62] = (uint8_t)c;
    r[63] = (uint8_t)(c >> 8);
}

static void test_defaults(void)
{
    tnc_settings_t s;
    tnc_settings_defaults(&s);
    CHECK(s.hw.input_gain == 0u);
    CHECK(s.hw.input_twist == 0);
    CHECK(s.hw.output_gain == 255u);
    CHECK(s.hw.output_twist == 50u);
    CHECK(s.hw.passall == 0u);
    CHECK(s.hw.ptt_channel == TNC_PTT_SIMPLEX);
    CHECK(s.hw.modem_type == TNC_MODEM_1200);
    CHECK(s.hw.m17_can == 0u);
    CHECK(s.hw.m17_tx_invert == 0u);
    CHECK(s.hw.digi_enable == 0u);
    CHECK(s.hw.bt_enable == 1u);
    CHECK(!ax25_call_is_set(&s.hw.digi_call));
    for (unsigned p = 0; p < KISS_PORTS; p++) {
        CHECK(s.kiss[p].txdelay == 50u && s.kiss[p].persist == 63u && s.kiss[p].slot_time == 10u &&
              s.kiss[p].txtail == 0u && s.kiss[p].full_duplex == 0u);
    }
}

static void test_roundtrip(void)
{
    tnc_settings_t a, b;
    uint8_t r[TNC_REC_SIZE];
    uint32_t seq = 0;
    sample(&a);
    tnc_rec_encode(&a, 0x12345678u, r);
    CHECK(r[0] == 0x4Bu && r[1] == 0x53u && r[2] == 2u);
    CHECK(tnc_rec_decode(r, &b, &seq));
    CHECK(equal(&a, &b));
    CHECK(seq == 0x12345678u);
}

static void test_crc_rejects(void)
{
    tnc_settings_t a, b;
    uint8_t r[TNC_REC_SIZE];
    uint32_t seq;
    sample(&a);
    for (unsigned i = 0; i < TNC_REC_SIZE; i++) {
        tnc_rec_encode(&a, 7u, r);
        r[i] ^= 0x01u;
        CHECK(!tnc_rec_decode(r, &b, &seq));
    }
}

static void test_version_rejects(void)
{
    tnc_settings_t a, b;
    uint8_t r[TNC_REC_SIZE];
    uint32_t seq;
    sample(&a);
    tnc_rec_encode(&a, 7u, r);
    r[2] = 1u; /* v1 record with a correct CRC */
    fix_crc(r);
    CHECK(!tnc_rec_decode(r, &b, &seq));
}

static void test_v2_fields(void)
{
    tnc_settings_t a, b;
    uint8_t r[TNC_REC_SIZE];
    uint32_t seq;
    CHECK(TNC_REC_SIZE == 64u);
    sample(&a);
    tnc_rec_encode(&a, 9u, r);
    CHECK(r[23] == 1u);
    CHECK(memcmp(&r[24], "N0CALL", 6) == 0 && r[30] == 7u);
    CHECK(r[31] == TNC_MODEM_300);
    CHECK(r[32] == 7u);
    CHECK(r[33] == 1u);
    for (unsigned i = 13; i < 18; i++) {
        CHECK(r[i] == 0u); /* legacy port 1 bytes zeroed */
    }
    CHECK(r[34] == 1u); /* digi_enable */
    CHECK(r[35] == 1u); /* bt_disable (bt_enable == 0) */
    CHECK(r[36] == 0u); /* fx25_mode default off */
    for (unsigned i = 37; i < 62; i++) {
        CHECK(r[i] == 0u);
    }
    /* fx25_mode round-trip and clamping. */
    a.hw.fx25_mode = TNC_FX25_AUTO;
    tnc_rec_encode(&a, 12u, r);
    CHECK(r[36] == TNC_FX25_AUTO);
    CHECK(tnc_rec_decode(r, &b, &seq));
    CHECK(b.hw.fx25_mode == TNC_FX25_AUTO);
    r[36] = 99u;
    fix_crc(r);
    CHECK(tnc_rec_decode(r, &b, &seq));
    CHECK(b.hw.fx25_mode == TNC_FX25_OFF);
    a.hw.fx25_mode = TNC_FX25_OFF;
    tnc_rec_encode(&a, 9u, r);
    /* Legacy v1.3.0/v2.1.0 v2 record: non-zero bytes 13..17, bytes 31..33 == 0 -> decodes as 1200, CAN=0, invert=0. */
    r[13] = 70u;
    r[14] = 200u;
    r[31] = 0u;
    r[32] = 0u;
    r[33] = 0u;
    fix_crc(r);
    CHECK(tnc_rec_decode(r, &b, &seq));
    CHECK(b.kiss[0].txdelay == 30u && b.hw.ptt_channel == TNC_PTT_MULTIPLEX);
    CHECK(b.hw.modem_type == TNC_MODEM_1200 && b.hw.m17_can == 0u && b.hw.m17_tx_invert == 0u);
    /* TNC_MODEM_9600 and TNC_MODEM_M17 encode and decode cleanly. */
    a.hw.modem_type = TNC_MODEM_9600;
    tnc_rec_encode(&a, 10u, r);
    CHECK(r[31] == TNC_MODEM_9600);
    CHECK(tnc_rec_decode(r, &b, &seq));
    CHECK(b.hw.modem_type == TNC_MODEM_9600);
    a.hw.modem_type = TNC_MODEM_M17;
    tnc_rec_encode(&a, 11u, r);
    CHECK(r[31] == TNC_MODEM_M17);
    CHECK(tnc_rec_decode(r, &b, &seq));
    CHECK(b.hw.modem_type == TNC_MODEM_M17 && b.hw.m17_can == 7u && b.hw.m17_tx_invert == 1u);
    /* Invalid modem_type byte clamps to 1200; out-of-range M17 CAN/invert clamp. */
    r[31] = 99u;
    r[32] = 30u;
    r[33] = 5u;
    fix_crc(r);
    CHECK(tnc_rec_decode(r, &b, &seq));
    CHECK(b.hw.modem_type == TNC_MODEM_1200 && b.hw.m17_can == 15u && b.hw.m17_tx_invert == 1u);
    /* any non-zero PTT channel byte decodes as multiplex */
    r[23] = 5u;
    fix_crc(r);
    CHECK(tnc_rec_decode(r, &b, &seq));
    CHECK(b.hw.ptt_channel == TNC_PTT_MULTIPLEX);
    /* invalid call bytes decode with the call cleared */
    memcpy(&r[24], "N0#ALL", 6);
    fix_crc(r);
    CHECK(tnc_rec_decode(r, &b, &seq));
    CHECK(!ax25_call_is_set(&b.hw.digi_call));
    /* SSID above 15 is invalid too */
    tnc_rec_encode(&a, 9u, r);
    r[30] = 16u;
    fix_crc(r);
    CHECK(tnc_rec_decode(r, &b, &seq));
    CHECK(!ax25_call_is_set(&b.hw.digi_call));
}

static void test_decode_clamps(void)
{
    tnc_settings_t a, b;
    uint8_t r[TNC_REC_SIZE];
    uint32_t seq;
    sample(&a);
    tnc_rec_encode(&a, 7u, r);
    /* header 8 bytes, kiss params 10 bytes, then the hw fields */
    r[18] = 9u;           /* input_gain */
    r[19] = (uint8_t)-20; /* input_twist */
    r[21] = 200u;         /* output_twist */
    r[22] = 5u;           /* passall */
    fix_crc(r);
    CHECK(tnc_rec_decode(r, &b, &seq));
    CHECK(b.hw.input_gain == 4u);
    CHECK(b.hw.input_twist == -3);
    CHECK(b.hw.output_twist == 100u);
    CHECK(b.hw.passall == 1u);
}

static void test_erased(void)
{
    tnc_settings_t b;
    uint8_t r[TNC_REC_SIZE];
    uint32_t seq;
    memset(r, 0xFF, sizeof r);
    CHECK(tnc_rec_erased(r));
    CHECK(!tnc_rec_decode(r, &b, &seq));
    for (unsigned i = 0; i < TNC_REC_SIZE; i++) {
        memset(r, 0xFF, sizeof r);
        r[i] = 0xFEu;
        CHECK(!tnc_rec_erased(r));
    }
}

static void test_rev3_digi_and_bt_fields(void)
{
    tnc_settings_t a, b;
    uint8_t r[TNC_REC_SIZE];
    uint32_t seq;
    sample(&a);
    tnc_rec_encode(&a, 11u, r);
    CHECK(r[34] == 1u); /* digi_enable */
    CHECK(r[35] == 1u); /* bt_disable (bt_enable == 0) */
    CHECK(tnc_rec_decode(r, &b, &seq));
    CHECK(b.hw.digi_enable == 1u && b.hw.bt_enable == 0u);

    /* Legacy v2 record has zeros in bytes 34..35 -> digi off, BT enabled by default */
    r[34] = 0u;
    r[35] = 0u;
    fix_crc(r);
    CHECK(tnc_rec_decode(r, &b, &seq));
    CHECK(b.hw.digi_enable == 0u && b.hw.bt_enable == 1u);
}

int main(void)
{
    test_defaults();
    test_roundtrip();
    test_crc_rejects();
    test_version_rejects();
    test_v2_fields();
    test_rev3_digi_and_bt_fields();
    test_decode_clamps();
    test_erased();
    if (g_failures) {
        printf("%d check(s) failed\n", g_failures);
        return EXIT_FAILURE;
    }
    printf("all tnc_settings tests passed\n");
    return EXIT_SUCCESS;
}
