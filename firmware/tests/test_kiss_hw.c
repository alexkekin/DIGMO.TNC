/* PC unit tests for app/kiss/kiss_hw (Mobilinkd TNC3 SetHardware dispatcher). */
#include "kiss_hw.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_failures;

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            printf("%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond);  \
            g_failures++;                                                    \
        }                                                                    \
    } while (0)

/* ---- fakes ---- */

#define MAX_OPS 16
static struct {
    unsigned n;
    uint8_t port[MAX_OPS];
    kiss_hw_op_t op[MAX_OPS];
    uint16_t arg[MAX_OPS];
    bool refuse;
} g_ops;

static bool fake_op(void *ctx, uint8_t port, kiss_hw_op_t op, uint16_t arg)
{
    (void)ctx;
    if (g_ops.refuse) {
        return false;
    }
    if (g_ops.n < MAX_OPS) {
        g_ops.port[g_ops.n] = port;
        g_ops.op[g_ops.n] = op;
        g_ops.arg[g_ops.n] = arg;
    }
    g_ops.n++;
    return true;
}

static size_t g_nstats;
static unsigned g_resets;

static void fake_stats(void *ctx, tnc_stat_emit_fn emit, void *emit_ctx)
{
    (void)ctx;
    for (size_t i = 0; i < g_nstats; i++) {
        emit(emit_ctx, (uint8_t)(i + 1u), 0x01020304u + (uint32_t)i);
    }
}

static void fake_reset(void *ctx)
{
    (void)ctx;
    g_resets++;
}

/* ---- decode the reply batch back into frames ---- */

#define MAX_FR 40
typedef struct {
    uint8_t cmd;
    size_t len;
    uint8_t d[KISS_REPLY_MAX];
} frame_t;
static frame_t g_fr[MAX_FR];
static unsigned g_nfr;

static void decode(const kiss_reply_t *r)
{
    g_nfr = 0;
    size_t i = 0;
    while (i < r->len) {
        CHECK(r->buf[i] == KISS_FEND);
        i++;
        frame_t *f = &g_fr[g_nfr < MAX_FR ? g_nfr : MAX_FR - 1];
        f->cmd = r->buf[i++];
        f->len = 0;
        while (i < r->len && r->buf[i] != KISS_FEND) {
            uint8_t b = r->buf[i++];
            if (b == KISS_FESC) {
                b = r->buf[i++] == KISS_TFEND ? KISS_FEND : KISS_FESC;
            }
            f->d[f->len++] = b;
        }
        i++; /* closing FEND */
        g_nfr++;
    }
}

static tnc_settings_t g_set;
static kiss_reply_t g_rep;
static kiss_hw_t g_h;
static int g_boot_calls;

static void fake_enter_boot(void *ctx)
{
    (void)ctx;
    g_boot_calls++;
}

static void setup(void)
{
    tnc_settings_defaults(&g_set);
    kiss_reply_init(&g_rep);
    memset(&g_ops, 0, sizeof g_ops);
    g_nstats = 0;
    g_resets = 0;
    g_boot_calls = 0;
    kiss_hw_init(&g_h);
    g_h.set = &g_set;
    g_h.reply = &g_rep;
    g_h.op = fake_op;
    g_h.stats = fake_stats;
    g_h.stats_reset = fake_reset;
    g_h.enter_boot = fake_enter_boot;
    g_h.ctx = NULL;
    g_h.serial = "0123456789ABCDEF01234567";
}

static void req(uint8_t port, const uint8_t *d, size_t n)
{
    kiss_reply_clear(&g_rep);
    kiss_hw_request(&g_h, port, d, n);
    decode(&g_rep);
}

#define REQ(port, ...)                                                       \
    do {                                                                     \
        const uint8_t r_[] = { __VA_ARGS__ };                                \
        req((port), r_, sizeof r_);                                          \
    } while (0)

static bool frame_is(unsigned k, uint8_t cmd, const uint8_t *d, size_t n)
{
    return k < g_nfr && g_fr[k].cmd == cmd && g_fr[k].len == n && memcmp(g_fr[k].d, d, n) == 0;
}

#define FRAME_IS(k, cmd, ...)                                                \
    ({                                                                       \
        const uint8_t e_[] = { __VA_ARGS__ };                                \
        frame_is((k), (cmd), e_, sizeof e_);                                 \
    })

/* ---- tests ---- */

static void test_get_input_gain(void)
{
    setup();
    g_set.hw.input_gain = 3u;
    REQ(0, 0x0D);
    CHECK(g_nfr == 1u);
    CHECK(FRAME_IS(0, 0x06, 0x0D, 0x00, 0x03));
}

static void test_set_input_gain_clamps(void)
{
    setup();
    REQ(1, 0x02, 0x00, 0x09);
    CHECK(g_set.hw.input_gain == 4u);
    CHECK(g_nfr == 1u);
    CHECK(FRAME_IS(0, 0x16, 0x0D, 0x00, 0x04));
}

static void test_set_output_gain(void)
{
    setup();
    REQ(0, 0x01, 0x01, 0x2C);
    CHECK(g_set.hw.output_gain == 255u);
    CHECK(FRAME_IS(0, 0x06, 0x0C, 0x00, 0xFF));
    REQ(0, 0x01, 0x00, 0x80);
    CHECK(g_set.hw.output_gain == 128u);
    CHECK(FRAME_IS(0, 0x06, 0x0C, 0x00, 0x80));
}

static void test_twists(void)
{
    setup();
    REQ(0, 0x18, 0xF6);
    CHECK(g_set.hw.input_twist == -3);
    CHECK(FRAME_IS(0, 0x06, 0x19, 0xFD));
    REQ(0, 0x1A, 0x96);
    CHECK(g_set.hw.output_twist == 100u);
    CHECK(FRAME_IS(0, 0x06, 0x1B, 0x64));
    REQ(0, 0x19);
    CHECK(FRAME_IS(0, 0x06, 0x19, 0xFD));
    REQ(0, 0x1B);
    CHECK(FRAME_IS(0, 0x06, 0x1B, 0x64));
}

static void test_kiss_params_get(void)
{
    setup();
    g_set.kiss[0].txdelay = 30u;
    g_set.kiss[0].persist = 99u;
    g_set.kiss[0].full_duplex = 1u;
    REQ(0, 0x21);
    CHECK(FRAME_IS(0, 0x06, 0x21, 0x1E));
    REQ(0, 0x22);
    CHECK(FRAME_IS(0, 0x06, 0x22, 99));
    REQ(0, 0x25);
    CHECK(FRAME_IS(0, 0x06, 0x25, 0x01));
}

static void test_tones(void)
{
    setup();
    REQ(1, 0x07);
    REQ(1, 0x08);
    REQ(1, 0x09);
    REQ(1, 0x0A);
    CHECK(g_nfr == 0u);
    CHECK(g_ops.n == 4u);
    CHECK(g_ops.op[0] == KISS_HW_OP_TONE_MARK && g_ops.op[1] == KISS_HW_OP_TONE_SPACE &&
          g_ops.op[2] == KISS_HW_OP_TONE_BOTH && g_ops.op[3] == KISS_HW_OP_TONE_STOP);
    CHECK(g_ops.port[0] == 1u && g_ops.port[3] == 1u);
}

/* Each value of GET_ALL_VALUES also answers on its own (digmo info asks them one by one). */
static void test_single_gets(void)
{
    setup();
    REQ(0, 0x7B);
    CHECK(g_nfr == 1u && FRAME_IS(0, 0x06, 0x7B, 0x02, 0x01));
    REQ(0, 0x7C);
    CHECK(g_nfr == 1u && FRAME_IS(0, 0x06, 0x7C, 0x00, 0x00));
    REQ(0, 0x7D);
    CHECK(g_nfr == 1u && FRAME_IS(0, 0x06, 0x7D, 0x00, TNC_INPUT_GAIN_MAX));
    REQ(0, 0x79);
    CHECK(g_nfr == 1u && FRAME_IS(0, 0x06, 0x79, (uint8_t)(int8_t)TNC_INPUT_TWIST_MIN));
    REQ(1, 0x7A);
    CHECK(g_nfr == 1u && FRAME_IS(0, 0x16, 0x7A, (uint8_t)TNC_INPUT_TWIST_MAX));
    CHECK(g_h.short_req == 0u);
}

static void test_get_all_values_order(void)
{
    setup();
    REQ(0, 0x7F);
    const uint8_t first[] = { 0x7B, 0x28, 0x29, 0x2F, 0x0C, 0x1B, 0x0D, 0x19, 0x21, 0x22, 0x23,
                              0x24, 0x25, 0x50, 0x52, 0x7E, 0x7C, 0x7D, 0x79, 0x7A, 0xC1, 0xC1 };
    CHECK(g_nfr == sizeof first);
    for (unsigned k = 0; k < g_nfr && k < sizeof first; k++) {
        CHECK(g_fr[k].cmd == 0x06);
        CHECK(g_fr[k].d[0] == first[k]);
    }
    CHECK(FRAME_IS(0, 0x06, 0x7B, 0x02, 0x01));
    CHECK(FRAME_IS(1, 0x06, 0x28, '2', '.', '4', '.', '0'));
    CHECK(FRAME_IS(2, 0x06, 0x29, 'D', 'I', 'G', 'M', 'O', '.', 'T', 'N', 'C', '.', 'V', '.', '1',
                   '.', '0'));
    CHECK(g_fr[3].len == 25u && memcmp(&g_fr[3].d[1], "0123456789ABCDEF01234567", 24) == 0);
    CHECK(FRAME_IS(4, 0x06, 0x0C, 0x00, 0xFF));
    CHECK(FRAME_IS(5, 0x06, 0x1B, 50));
    CHECK(FRAME_IS(6, 0x06, 0x0D, 0x00, 0x00));
    CHECK(FRAME_IS(7, 0x06, 0x19, 0x00));
    CHECK(FRAME_IS(13, 0x06, 0x50, 0x00));
    CHECK(FRAME_IS(14, 0x06, 0x52, 0x00));
    CHECK(FRAME_IS(15, 0x06, 0x7E, 0x08, 0x06));
    CHECK(FRAME_IS(16, 0x06, 0x7C, 0x00, 0x00));
    CHECK(FRAME_IS(17, 0x06, 0x7D, 0x00, 0x04));
    CHECK(FRAME_IS(18, 0x06, 0x79, 0xFD));
    CHECK(FRAME_IS(19, 0x06, 0x7A, 0x09));
    CHECK(FRAME_IS(20, 0x06, 0xC1, 0x81, 0x01));
    CHECK(FRAME_IS(21, 0x06, 0xC1, 0x83, 0x01, 0x02, 0x03, 0x04));
}

static void test_level_poll_stream(void)
{
    setup();
    REQ(0, 0x04);
    CHECK(g_nfr == 1u && FRAME_IS(0, 0x06, 0x04, 0x00));
    CHECK(g_ops.n == 1u && g_ops.op[0] == KISS_HW_OP_LEVEL_POLL);
    REQ(0, 0x05);
    CHECK(g_nfr == 0u);
    CHECK(g_ops.n == 2u && g_ops.op[1] == KISS_HW_OP_LEVEL_STREAM);
    CHECK(g_h.streaming);
    REQ(0, 0x0D);
    CHECK(g_ops.n == 3u && g_ops.op[2] == KISS_HW_OP_LEVEL_STOP);
    CHECK(!g_h.streaming);
    CHECK(g_nfr == 1u && FRAME_IS(0, 0x06, 0x0D, 0x00, 0x00));
    const uint8_t lv[8] = { 1, 2, 3, 4, 5, 6, 7, 8 };
    kiss_reply_clear(&g_rep);
    kiss_hw_result(&g_h, 0, KISS_HW_RES_LEVEL, lv, sizeof lv);
    decode(&g_rep);
    CHECK(g_nfr == 1u && FRAME_IS(0, 0x06, 0x04, 1, 2, 3, 4, 5, 6, 7, 8));
}

static void result(uint8_t port, kiss_hw_res_t res, const uint8_t *d, size_t n)
{
    kiss_reply_clear(&g_rep);
    kiss_hw_result(&g_h, port, res, d, n);
    decode(&g_rep);
}

static void test_save_deferred(void)
{
    setup();
    REQ(0, 0x00);
    CHECK(g_nfr == 0u);
    CHECK(g_ops.n == 1u && g_ops.op[0] == KISS_HW_OP_SAVE);
    const uint8_t ok = 1u, bad = 0u;
    result(0, KISS_HW_RES_SAVE, &ok, 1);
    CHECK(g_nfr == 1u && FRAME_IS(0, 0x06, 0x20, 0x2A));
    result(0, KISS_HW_RES_SAVE, &bad, 1);
    CHECK(g_nfr == 0u);
    REQ(1, 0x2A);
    CHECK(g_nfr == 0u);
    CHECK(g_ops.n == 2u && g_ops.op[1] == KISS_HW_OP_SAVE && g_ops.port[1] == 1u);
}

static void test_adjust(void)
{
    setup();
    REQ(0, 0x2B);
    CHECK(g_ops.n == 1u && g_ops.op[0] == KISS_HW_OP_ADJUST);
    const uint8_t step = 2u;
    result(0, KISS_HW_RES_ADJUST, &step, 1);
    CHECK(g_set.hw.input_gain == 2u);
    CHECK(g_nfr == 1u && FRAME_IS(0, 0x06, 0x0D, 0x00, 0x02));
    CHECK(g_ops.n == 2u && g_ops.op[1] == KISS_HW_OP_SAVE);
}

static void test_twist_poll(void)
{
    setup();
    REQ(0, 0x2C);
    CHECK(g_nfr == 0u);
    CHECK(g_ops.n == 1u && g_ops.op[0] == KISS_HW_OP_TWIST_POLL);
    const uint8_t tw[4] = { 0xFA, 0x00, 0xF4, 0x00 };
    result(0, KISS_HW_RES_TWIST, tw, sizeof tw);
    CHECK(g_nfr == 1u && FRAME_IS(0, 0x06, 0x2C, 0xFA, 0x00, 0xF4, 0x00));
}

static void test_reset(void)
{
    setup();
    REQ(0, 0x0B);
    CHECK(g_nfr == 0u);
    CHECK(g_ops.n == 1u && g_ops.op[0] == KISS_HW_OP_RESET);
}

static void test_modem_type(void)
{
    setup();
    REQ(0, KISS_HW_EXTENDED, KISS_HW_EXT_GET_MODEM_TYPE);
    CHECK(FRAME_IS(0, 0x06, 0xC1, 0x81, KISS_HW_MODEM_1200));
    REQ(0, KISS_HW_EXTENDED, KISS_HW_EXT_SET_MODEM_TYPE, KISS_HW_MODEM_300);
    CHECK(g_set.hw.modem_type == TNC_MODEM_300);
    CHECK(FRAME_IS(0, 0x06, 0xC1, 0x81, KISS_HW_MODEM_300));
    REQ(0, KISS_HW_EXTENDED, KISS_HW_EXT_GET_MODEM_TYPE);
    CHECK(FRAME_IS(0, 0x06, 0xC1, 0x81, KISS_HW_MODEM_300));
    /* Invalid type ignored: keeps current type and echoes it. */
    REQ(0, KISS_HW_EXTENDED, KISS_HW_EXT_SET_MODEM_TYPE, 0x99);
    CHECK(g_set.hw.modem_type == TNC_MODEM_300);
    CHECK(FRAME_IS(0, 0x06, 0xC1, 0x81, KISS_HW_MODEM_300));
    /* Truncated SET_MODEM_TYPE -> short_req, no reply. */
    uint32_t sh = g_h.short_req;
    REQ(0, KISS_HW_EXTENDED, KISS_HW_EXT_SET_MODEM_TYPE);
    CHECK(g_nfr == 0u && g_h.short_req == sh + 1u);
    /* Switch to 9600, M17, and back to 1200. */
    REQ(0, KISS_HW_EXTENDED, KISS_HW_EXT_SET_MODEM_TYPE, KISS_HW_MODEM_9600);
    CHECK(g_set.hw.modem_type == TNC_MODEM_9600);
    CHECK(FRAME_IS(0, 0x06, 0xC1, 0x81, KISS_HW_MODEM_9600));
    REQ(0, KISS_HW_EXTENDED, KISS_HW_EXT_SET_MODEM_TYPE, KISS_HW_MODEM_M17);
    CHECK(g_set.hw.modem_type == TNC_MODEM_M17);
    CHECK(FRAME_IS(0, 0x06, 0xC1, 0x81, KISS_HW_MODEM_M17));
    REQ(0, KISS_HW_EXTENDED, KISS_HW_EXT_SET_MODEM_TYPE, KISS_HW_MODEM_1200);
    CHECK(g_set.hw.modem_type == TNC_MODEM_1200);
    CHECK(FRAME_IS(0, 0x06, 0xC1, 0x81, KISS_HW_MODEM_1200));
    REQ(0, KISS_HW_EXTENDED, KISS_HW_EXT_GET_MODEM_TYPES);
    CHECK(FRAME_IS(0, 0x06, 0xC1, 0x83, 0x01, 0x02, 0x03, 0x04));
}

static void test_stats(void)
{
    setup();
    g_nstats = 45u;
    REQ(0, 0xC4, 0x01);
    CHECK(g_nfr == 2u);
    CHECK(g_fr[0].cmd == 0x06 && g_fr[0].len == 2u + 40u * 5u);
    CHECK(g_fr[1].len == 2u + 5u * 5u);
    CHECK(g_fr[0].d[0] == 0xC4 && g_fr[0].d[1] == 0x01);
    CHECK(g_fr[0].d[2] == 1u && g_fr[0].d[3] == 0x01 && g_fr[0].d[4] == 0x02 &&
          g_fr[0].d[5] == 0x03 && g_fr[0].d[6] == 0x04);
    CHECK(g_fr[1].d[2] == 41u && g_fr[1].d[6] == 0x04 + 40u);
    /* a reply ends with a frame of fewer than 40 records: after full frames, an empty one */
    g_nstats = 80u;
    REQ(0, 0xC4, 0x01);
    CHECK(g_nfr == 3u && g_rep.dropped == 0u);
    CHECK(g_fr[1].len == 2u + 40u * 5u && g_fr[1].d[2] == 41u);
    CHECK(FRAME_IS(2, 0x06, 0xC4, 0x01));
    /* 86 stats (3 frames: 40 + 40 + 6) must fit in KISS_REPLY_MAX with zero drops */
    g_nstats = 86u;
    REQ(0, 0xC4, 0x01);
    CHECK(g_nfr == 3u && g_rep.dropped == 0u);
    CHECK(g_fr[0].len == 2u + 40u * 5u && g_fr[0].d[2] == 1u);
    CHECK(g_fr[1].len == 2u + 40u * 5u && g_fr[1].d[2] == 41u);
    CHECK(g_fr[2].len == 2u + 6u * 5u && g_fr[2].d[2] == 81u && g_fr[2].d[27] == 86u);
    g_nstats = 0u;
    REQ(0, 0xC4, 0x01);
    CHECK(g_nfr == 1u && FRAME_IS(0, 0x06, 0xC4, 0x01));
    REQ(0, 0xC4, 0x02);
    CHECK(g_resets == 1u);
    CHECK(g_nfr == 1u && FRAME_IS(0, 0x06, 0xC4, 0x02));
    REQ(0, 0xC4, 0x00);
    CHECK(g_nfr == 1u && FRAME_IS(0, 0x06, 0xC4, 0x00, 0x01));
}

static void test_unknown_no_reply(void)
{
    setup();
    REQ(0, 0x06);
    REQ(0, 0x31);
    REQ(0, 0x53, 0x01);
    REQ(0, 0x4A);
    REQ(0, 0x99);
    CHECK(g_nfr == 0u);
    CHECK(g_ops.n == 0u);
    CHECK(g_h.unknown == 5u);
}

static void test_short_requests_ignored(void)
{
    setup();
    tnc_settings_t before = g_set;
    REQ(0, 0x02);
    REQ(0, 0x02, 0x00);
    REQ(0, 0x18);
    REQ(0, 0x1A);
    REQ(0, 0x51);
    REQ(0, 0xC1);
    REQ(0, 0xC4);
    REQ(0, 0x4F);
    REQ(0, 0xC5);
    CHECK(g_nfr == 0u);
    CHECK(memcmp(&before.hw, &g_set.hw, sizeof before.hw) == 0);
    CHECK(g_h.short_req == 9u);
}

static void test_ptt_channel_passall(void)
{
    setup();
    REQ(0, 0x4F, 0x01);
    CHECK(g_nfr == 0u);
    REQ(0, 0x50);
    CHECK(FRAME_IS(0, 0x06, 0x50, 0x01));
    REQ(0, 0x51, 0x01);
    CHECK(g_set.hw.passall == 1u);
    CHECK(FRAME_IS(0, 0x06, 0x52, 0x01));
    REQ(0, 0x52);
    CHECK(FRAME_IS(0, 0x06, 0x52, 0x01));
}

static void test_ptt_channel_values(void)
{
    setup();
    REQ(0, 0x4F, 0x07);
    CHECK(g_set.hw.ptt_channel == 1u);
    REQ(0, 0x50);
    CHECK(FRAME_IS(0, 0x06, 0x50, 0x01));
    REQ(0, 0x7F);
    CHECK(FRAME_IS(13, 0x06, 0x50, 0x01));
    REQ(0, 0x4F, 0x00);
    CHECK(g_set.hw.ptt_channel == 0u);
    REQ(0, 0x50);
    CHECK(FRAME_IS(0, 0x06, 0x50, 0x00));
}

static void test_digi_call(void)
{
    setup();
    REQ(0, 0xC5, 0x02, 'n', '0', 'c', 'a', 'l', 'l', '-', '1');
    CHECK(FRAME_IS(0, 0x06, 0xC5, 0x02, 0x01));
    REQ(0, 0xC5, 0x01);
    CHECK(FRAME_IS(0, 0x06, 0xC5, 0x01, 'N', '0', 'C', 'A', 'L', 'L', '-', '1'));
    REQ(0, 0xC5, 0x02, 'N', '0', 'C', 'A', 'L', 'L', '-', '1', '6');
    CHECK(FRAME_IS(0, 0x06, 0xC5, 0x02, 0x00));
    REQ(0, 0xC5, 0x01);
    CHECK(FRAME_IS(0, 0x06, 0xC5, 0x01, 'N', '0', 'C', 'A', 'L', 'L', '-', '1'));
    REQ(0, 0xC5, 0x02, 'W', 'I', 'D', 'E', '1', '-', '1');
    CHECK(FRAME_IS(0, 0x06, 0xC5, 0x02, 0x00));
    REQ(0, 0xC5, 0x02, 'r', 'e', 'l', 'a', 'y');
    CHECK(FRAME_IS(0, 0x06, 0xC5, 0x02, 0x00));
    REQ(0, 0xC5, 0x01);
    CHECK(FRAME_IS(0, 0x06, 0xC5, 0x01, 'N', '0', 'C', 'A', 'L', 'L', '-', '1'));
    REQ(0, 0xC5, 0x02);
    CHECK(FRAME_IS(0, 0x06, 0xC5, 0x02, 0x01));
    REQ(0, 0xC5, 0x01);
    CHECK(FRAME_IS(0, 0x06, 0xC5, 0x01));
    REQ(0, 0xC5, 0x03);
    CHECK(FRAME_IS(0, 0x06, 0xC5, 0x03, 0x00));
    g_h.digi_jumper = true;
    REQ(0, 0xC5, 0x03);
    CHECK(FRAME_IS(0, 0x06, 0xC5, 0x03, 0x01));
    uint32_t unk = g_h.unknown;
    REQ(0, 0xC5, 0x09);
    CHECK(g_nfr == 0u && g_h.unknown == unk + 1u);
}

static void test_stream_stop_retried(void)
{
    setup();
    REQ(0, 0x05);
    CHECK(g_h.streaming && g_ops.n == 1u);
    g_ops.refuse = true;
    REQ(0, 0x0C);
    CHECK(g_nfr == 1u && FRAME_IS(0, 0x06, 0x0C, 0x00, 0xFF));
    CHECK(g_h.streaming); /* the stop did not reach the modem task */
    CHECK(g_ops.n == 1u);
    g_ops.refuse = false;
    REQ(0, 0x0D);
    CHECK(g_ops.n == 2u && g_ops.op[1] == KISS_HW_OP_LEVEL_STOP);
    CHECK(!g_h.streaming);
}

static void test_op_queue_full(void)
{
    setup();
    g_ops.refuse = true;
    REQ(0, 0x07);
    CHECK(g_h.ops_dropped == 1u);
}

static void check_one_op(kiss_hw_op_t op, uint16_t arg)
{
    CHECK(g_nfr == 0u && g_ops.n == 1u && g_ops.op[0] == op && g_ops.arg[0] == arg);
}

static void test_loopback_defaults(void)
{
    setup();
    REQ(0, 0xC6, 0x01);
    check_one_op(KISS_HW_OP_LOOPBACK_START, 0x0001u);
}

static void test_loopback_mode_only(void)
{
    setup();
    REQ(0, 0xC6, 0x01, 0x01);
    check_one_op(KISS_HW_OP_LOOPBACK_START, 0x0101u);
}

static void test_loopback_mode_count(void)
{
    setup();
    REQ(0, 0xC6, 0x01, 0x00, 0x05);
    check_one_op(KISS_HW_OP_LOOPBACK_START, 0x0005u);
}

static void test_loopback_bad_args(void)
{
    setup();
    REQ(0, 0xC6, 0x01, 0x00, 0x00);
    CHECK(FRAME_IS(0, 0x06, 0xC6, 0x01, 0x03, 0, 0, 0, 0, 0) && g_ops.n == 0u);
    REQ(0, 0xC6, 0x01, 0x02, 0x01);
    CHECK(FRAME_IS(0, 0x06, 0xC6, 0x01, 0x03, 0, 0, 0, 0, 0) && g_ops.n == 0u);
}

static void test_loopback_stop(void)
{
    setup();
    REQ(0, 0xC6, 0x02);
    check_one_op(KISS_HW_OP_LOOPBACK_STOP, 0u);
}

static void test_loopback_result(void)
{
    setup();
    const uint8_t res[6] = { 0, 3, 3, 0, 0, 0 };
    kiss_reply_clear(&g_rep);
    kiss_hw_result(&g_h, 0, KISS_HW_RES_LOOPBACK, res, sizeof res);
    decode(&g_rep);
    CHECK(FRAME_IS(0, 0x06, 0xC6, 0x01, 0x00, 0x03, 0x03, 0x00, 0x00, 0x00));
}

static void test_loopback_unknown_sub(void)
{
    setup();
    REQ(0, 0xC6, 0x03);
    CHECK(g_nfr == 0u && g_ops.n == 0u && g_h.unknown == 1u);
}

static void test_boot_enter_replies_and_calls(void)
{
    setup();
    REQ(0, 0xC7, 0x01);
    CHECK(FRAME_IS(0, 0x06, 0xC7, 0x01) && g_boot_calls == 1 && g_ops.n == 0u);
    REQ(1, 0xC7, 0x01);
    CHECK(FRAME_IS(0, 0x16, 0xC7, 0x01) && g_boot_calls == 2);
}

static void test_boot_short(void)
{
    setup();
    REQ(0, 0xC7);
    CHECK(g_nfr == 0u && g_h.short_req == 1u && g_boot_calls == 0);
}

static void test_boot_unknown_sub(void)
{
    setup();
    REQ(0, 0xC7, 0x02);
    CHECK(g_nfr == 0u && g_h.unknown == 1u && g_boot_calls == 0);
}

static void test_meter_ops_and_results(void)
{
    setup();
    REQ(0, 0xC8, 0x00);
    check_one_op(KISS_HW_OP_METER, KISS_HW_METER_STOP);

    setup();
    REQ(0, 0xC8, 0x01);
    check_one_op(KISS_HW_OP_METER, KISS_HW_METER_START);

    setup();
    REQ(1, 0xC8, 0x02);
    CHECK(g_nfr == 0u && g_ops.n == 1u && g_ops.port[0] == 1u &&
          g_ops.op[0] == KISS_HW_OP_METER && g_ops.arg[0] == KISS_HW_METER_GET);

    const uint8_t r_off[2] = { KISS_HW_METER_STOP, KISS_HW_METER_OFF };
    kiss_reply_clear(&g_rep);
    kiss_hw_result(&g_h, 0, KISS_HW_RES_METER, r_off, sizeof r_off);
    decode(&g_rep);
    CHECK(FRAME_IS(0, 0x06, 0xC8, 0x00, 0x00));

    const uint8_t r_busy[2] = { KISS_HW_METER_START, KISS_HW_METER_BUSY };
    kiss_reply_clear(&g_rep);
    kiss_hw_result(&g_h, 0, KISS_HW_RES_METER, r_busy, sizeof r_busy);
    decode(&g_rep);
    CHECK(FRAME_IS(0, 0x06, 0xC8, 0x01, 0x02));

    const uint8_t r_on[2] = { KISS_HW_METER_GET, KISS_HW_METER_ON };
    kiss_reply_clear(&g_rep);
    kiss_hw_result(&g_h, 1, KISS_HW_RES_METER, r_on, sizeof r_on);
    decode(&g_rep);
    CHECK(FRAME_IS(0, 0x16, 0xC8, 0x02, 0x01));

    setup();
    REQ(0, 0xC8);
    CHECK(g_nfr == 0u && g_ops.n == 0u && g_h.short_req == 1u);

    setup();
    REQ(0, 0xC8, 0x99);
    CHECK(g_nfr == 0u && g_ops.n == 0u && g_h.unknown == 1u);

    CHECK(strcmp(KISS_HW_FW_VERSION, "2.4.0") == 0);
}

static void test_m17_params(void)
{
    setup();
    /* Default GET */
    REQ(0, 0xC9, 0x01);
    CHECK(g_nfr == 1u && FRAME_IS(0, 0x06, 0xC9, 0x01, 0x00, 0x00));
    /* SET valid */
    REQ(0, 0xC9, 0x02, 0x0A, 0x01);
    CHECK(g_set.hw.m17_can == 10u && g_set.hw.m17_tx_invert == 1u);
    CHECK(g_nfr == 1u && FRAME_IS(0, 0x06, 0xC9, 0x01, 0x0A, 0x01));
    /* GET echoes back */
    REQ(1, 0xC9, 0x01);
    CHECK(g_nfr == 1u && FRAME_IS(0, 0x16, 0xC9, 0x01, 0x0A, 0x01));
    /* SET clamps out-of-range values */
    REQ(0, 0xC9, 0x02, 0x20, 0x05);
    CHECK(g_set.hw.m17_can == 15u && g_set.hw.m17_tx_invert == 1u);
    CHECK(FRAME_IS(0, 0x06, 0xC9, 0x01, 0x0F, 0x01));
    /* SET reset back to 0, 0 */
    REQ(0, 0xC9, 0x02, 0x00, 0x00);
    CHECK(g_set.hw.m17_can == 0u && g_set.hw.m17_tx_invert == 0u);
    CHECK(FRAME_IS(0, 0x06, 0xC9, 0x01, 0x00, 0x00));
    /* Short requests */
    uint32_t sh = g_h.short_req;
    REQ(0, 0xC9);
    REQ(0, 0xC9, 0x02);
    REQ(0, 0xC9, 0x02, 0x01);
    CHECK(g_nfr == 0u && g_h.short_req == sh + 3u);
    /* Unknown subcommand */
    uint32_t unk = g_h.unknown;
    REQ(0, 0xC9, 0x99);
    CHECK(g_nfr == 0u && g_h.unknown == unk + 1u);
}

static uint32_t g_digi_changed_cnt;
static bool g_bt_enable_last;
static uint32_t g_bt_enable_cnt;
static uint8_t g_bridge_mode_last;
static uint8_t g_bridge_src_last;
static bool g_bridge_allow;

static void fake_digi_changed(void *ctx)
{
    (void)ctx;
    g_digi_changed_cnt++;
}

static void fake_bt_set_enable(void *ctx, bool en)
{
    (void)ctx;
    g_bt_enable_last = en;
    g_bt_enable_cnt++;
}

static bool fake_bt_bridge(void *ctx, uint8_t mode, uint8_t src)
{
    (void)ctx;
    g_bridge_mode_last = mode;
    g_bridge_src_last = src;
    return g_bridge_allow;
}

static void test_digi_enable(void)
{
    setup();
    g_digi_changed_cnt = 0u;
    g_h.digi_changed = fake_digi_changed;

    REQ(0, 0xC5, 0x04);
    CHECK(FRAME_IS(0, 0x06, 0xC5, 0x04, 0x00));

    REQ(0, 0xC5, 0x05, 0x01);
    CHECK(g_set.hw.digi_enable == 1u && g_digi_changed_cnt == 1u);
    CHECK(FRAME_IS(0, 0x06, 0xC5, 0x05, 0x01));

    REQ(0, 0xC5, 0x05, 0x00);
    CHECK(g_set.hw.digi_enable == 0u && g_digi_changed_cnt == 2u);
    CHECK(FRAME_IS(0, 0x06, 0xC5, 0x05, 0x00));

    uint32_t sh = g_h.short_req;
    REQ(0, 0xC5, 0x05);
    CHECK(g_h.short_req == sh + 1u);
}

static void test_bt_commands(void)
{
    setup();
    g_bt_enable_cnt = 0u;
    g_bridge_allow = true;
    g_h.bt_set_enable = fake_bt_set_enable;
    g_h.bt_bridge = fake_bt_bridge;
    g_h.bt_present = true;
    g_h.bt_connected = true;
    g_h.bt_mode = 1u;

    REQ(0, 0xCA, 0x01);
    CHECK(FRAME_IS(0, 0x06, 0xCA, 0x01, 0x01, 0x01, 0x01, 0x01));

    REQ(0, 0xCA, 0x02, 0x00);
    CHECK(g_set.hw.bt_enable == 0u && g_bt_enable_cnt == 1u && !g_bt_enable_last);
    CHECK(FRAME_IS(0, 0x06, 0xCA, 0x02, 0x00));

    /* Bridge over USB (src=0) succeeds for modes 1..3 */
    g_h.req_src = 0u;
    REQ(0, 0xCA, 0x03, 0x02);
    CHECK(g_bridge_mode_last == 2u && g_bridge_src_last == 0u);
    CHECK(FRAME_IS(0, 0x06, 0xCA, 0x03, 0x02, 0x01));

    /* Bridge over BT (src=1) is refused */
    g_h.req_src = 1u;
    REQ(0, 0xCA, 0x03, 0x03);
    CHECK(FRAME_IS(0, 0x06, 0xCA, 0x03, 0x03, 0x00));

    /* Bridge with invalid mode is refused */
    g_h.req_src = 0u;
    REQ(0, 0xCA, 0x03, 0x00);
    CHECK(FRAME_IS(0, 0x06, 0xCA, 0x03, 0x00, 0x00));

    /* Bridge when BM78 absent is refused */
    g_h.bt_present = false;
    REQ(0, 0xCA, 0x03, 0x02);
    CHECK(FRAME_IS(0, 0x06, 0xCA, 0x03, 0x02, 0x00));
}

static void test_fx25_cfg(void)
{
    setup();
    REQ(0, KISS_HW_FX25, KISS_HW_FX25_GET);
    CHECK(FRAME_IS(0, 0x06, 0xCB, 0x01, TNC_FX25_OFF));
    REQ(0, KISS_HW_FX25, KISS_HW_FX25_SET, TNC_FX25_AUTO);
    CHECK(g_set.hw.fx25_mode == TNC_FX25_AUTO);
    CHECK(FRAME_IS(0, 0x06, 0xCB, 0x01, TNC_FX25_AUTO));
    REQ(0, KISS_HW_FX25, KISS_HW_FX25_SET, TNC_FX25_64);
    CHECK(g_set.hw.fx25_mode == TNC_FX25_64);
    CHECK(FRAME_IS(0, 0x06, 0xCB, 0x01, TNC_FX25_64));
    /* Invalid value clamps to OFF. */
    REQ(0, KISS_HW_FX25, KISS_HW_FX25_SET, 0x77);
    CHECK(g_set.hw.fx25_mode == TNC_FX25_OFF);
    CHECK(FRAME_IS(0, 0x06, 0xCB, 0x01, TNC_FX25_OFF));
    /* Truncated SET -> short_req, no reply. */
    uint32_t sh = g_h.short_req;
    REQ(0, KISS_HW_FX25, KISS_HW_FX25_SET);
    CHECK(g_nfr == 0u && g_h.short_req == sh + 1u);
}

int main(void)
{
    test_get_input_gain();
    test_set_input_gain_clamps();
    test_set_output_gain();
    test_twists();
    test_kiss_params_get();
    test_tones();
    test_get_all_values_order();
    test_single_gets();
    test_level_poll_stream();
    test_save_deferred();
    test_adjust();
    test_twist_poll();
    test_reset();
    test_modem_type();
    test_stats();
    test_unknown_no_reply();
    test_short_requests_ignored();
    test_ptt_channel_passall();
    test_ptt_channel_values();
    test_digi_call();
    test_digi_enable();
    test_bt_commands();
    test_loopback_defaults();
    test_loopback_mode_only();
    test_loopback_mode_count();
    test_loopback_bad_args();
    test_loopback_stop();
    test_loopback_result();
    test_loopback_unknown_sub();
    test_boot_enter_replies_and_calls();
    test_boot_short();
    test_boot_unknown_sub();
    test_meter_ops_and_results();
    test_m17_params();
    test_fx25_cfg();
    test_op_queue_full();
    test_stream_stop_retried();
    if (g_failures) {
        printf("%d check(s) failed\n", g_failures);
        return EXIT_FAILURE;
    }
    printf("all kiss_hw tests passed\n");
    return EXIT_SUCCESS;
}
