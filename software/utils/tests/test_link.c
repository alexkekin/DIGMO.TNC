/* PC unit tests for the KISS link, the device check and the fake modem. */
#include "device.h"
#include "digmo.h"
#include "fake_modem.h"
#include "interrupt.h"
#include "kiss_hw.h"
#include "tnc_stat_ids.h"
#include "link.h"

#include <stdio.h>
#include <string.h>

#include "test_util.h"

static const uint8_t REQ_GAIN[] = {KISS_HW_GET_INPUT_GAIN};

/* Read everything written to f into buf (NUL-terminated). */
static void read_back(FILE *f, char *buf, size_t max)
{
    fflush(f);
    rewind(f);
    size_t n = fread(buf, 1, max - 1, f);
    buf[n] = '\0';
}

static bool frame_is(const link_frame_t *f, uint8_t port, uint8_t cmd, const uint8_t *data,
                     size_t len)
{
    return f->port == port && f->cmd == cmd && f->len == len && memcmp(f->data, data, len) == 0;
}

static void test_request_reply(void)
{
    static fake_modem_t fm;
    link_t l;
    link_frame_t f;
    fake_modem_init(&fm);
    link_init(&l, &fm.t, NULL);
    int st = link_request(&l, 0, REQ_GAIN, 1, KISS_HW_GET_INPUT_GAIN, -1, &f, 1000);
    CHECK(st == LINK_OK);
    const uint8_t want[] = {0x0D, 0x00, 0x00};
    CHECK(frame_is(&f, 0, KISS_CMD_SETHW, want, sizeof want));
    CHECK(fm.nsent == 1);
    CHECK(fake_modem_count_sent(&fm, KISS_CMD_SETHW, KISS_HW_GET_INPUT_GAIN) == 1);
    CHECK(link_skipped_data(&l) == 0);
}

static void test_skips_data(void)
{
    static fake_modem_t fm;
    link_t l;
    link_frame_t f;
    fake_modem_init(&fm);
    fm.data_between_replies = 3;
    link_init(&l, &fm.t, NULL);
    int st = link_request(&l, 0, REQ_GAIN, 1, KISS_HW_GET_INPUT_GAIN, -1, &f, 1000);
    CHECK(st == LINK_OK);
    const uint8_t want[] = {0x0D, 0x00, 0x00};
    CHECK(frame_is(&f, 0, KISS_CMD_SETHW, want, sizeof want));
    CHECK(link_skipped_data(&l) == 3);
}

static void test_escaped_reply(void)
{
    static fake_modem_t fm;
    link_t l;
    link_frame_t f;
    fake_modem_init(&fm);
    fm.output_gain = 0xC0;
    link_init(&l, &fm.t, NULL);
    const uint8_t req[] = {KISS_HW_GET_OUTPUT_GAIN};
    int st = link_request(&l, 0, req, 1, KISS_HW_GET_OUTPUT_GAIN, -1, &f, 1000);
    CHECK(st == LINK_OK);
    const uint8_t want[] = {0x0C, 0x00, 0xC0};
    CHECK(frame_is(&f, 0, KISS_CMD_SETHW, want, sizeof want));
}

static void test_timeout(void)
{
    static fake_modem_t fm;
    link_t l;
    link_frame_t f;
    fake_modem_init(&fm);
    fm.mute = true;
    link_init(&l, &fm.t, NULL);
    uint64_t t0 = fm.now;
    int st = link_request(&l, 0, REQ_GAIN, 1, KISS_HW_GET_INPUT_GAIN, -1, &f, 1000);
    CHECK(st == LINK_TIMEOUT);
    CHECK(fm.now - t0 >= 1000);
    CHECK(link_status_to_exit(st) == DIGMO_EXIT_TIMEOUT);
}

static void test_io_error_exit2(void)
{
    static fake_modem_t fm;
    link_t l;
    link_frame_t f;
    fake_modem_init(&fm);
    fm.fail_read_at_ms = 0;
    link_init(&l, &fm.t, NULL);
    int st = link_request(&l, 0, REQ_GAIN, 1, KISS_HW_GET_INPUT_GAIN, -1, &f, 1000);
    CHECK(st == LINK_IO);
    CHECK(link_status_to_exit(st) == 2);
    CHECK(link_status_to_exit(LINK_OK) == DIGMO_EXIT_OK);
}

static void test_interrupt(void)
{
    static fake_modem_t fm;
    link_t l;
    link_frame_t f;
    fake_modem_init(&fm);
    fm.mute = true;
    fm.interrupt_at_ms = 10;
    link_init(&l, &fm.t, NULL);
    int st = link_request(&l, 0, REQ_GAIN, 1, KISS_HW_GET_INPUT_GAIN, -1, &f, 1000);
    CHECK(st == LINK_INTR);
    CHECK(digmo_interrupted != 0);
    CHECK(fm.now >= 10 && fm.now < 1000);
    CHECK(link_status_to_exit(st) == DIGMO_EXIT_TIMEOUT);
    fake_modem_init(&fm); /* resets the flag */
    CHECK(digmo_interrupted == 0);
}

static void test_wait_second_byte_and_port(void)
{
    static fake_modem_t fm;
    link_t l;
    link_frame_t f;
    fake_modem_init(&fm);
    fm.kiss[0].txdelay = 0xDB;
    link_init(&l, &fm.t, NULL);
    /* Unrelated reply on port 0 is skipped while waiting for the requested subcommand. */
    const uint8_t req_other[] = {KISS_HW_GET_PERSIST};
    const uint8_t req[] = {KISS_HW_GET_TXDELAY};
    CHECK(link_send_hw(&l, 0, req_other, 1) == LINK_OK);
    CHECK(link_request(&l, 0, req, 1, KISS_HW_GET_TXDELAY, -1, &f, 1000) == LINK_OK);
    CHECK(f.port == 0 && f.len == 2 && f.data[1] == 0xDB);
    /* Second byte must match. */
    const uint8_t ver[] = {KISS_HW_STATS, 0x00};
    CHECK(link_request(&l, 0, ver, 2, KISS_HW_STATS, 0x00, &f, 1000) == LINK_OK);
    CHECK(f.len == 3 && f.data[2] == 1);
}

static void test_send_param(void)
{
    static fake_modem_t fm;
    link_t l;
    link_frame_t f;
    fake_modem_init(&fm);
    link_init(&l, &fm.t, NULL);
    CHECK(link_send_param(&l, 0, KISS_CMD_TXDELAY, 30) == LINK_OK);
    CHECK(fm.kiss[0].txdelay == 30);
    CHECK(fm.nsent == 1 && fm.sent[0].port == 0 && fm.sent[0].cmd == KISS_CMD_TXDELAY &&
          fm.sent[0].len == 1 && fm.sent[0].data[0] == 30);
    const uint8_t req[] = {KISS_HW_GET_TXDELAY};
    CHECK(link_request(&l, 0, req, 1, KISS_HW_GET_TXDELAY, -1, &f, 1000) == LINK_OK);
    CHECK(f.data[1] == 30);
}

static void test_trace(void)
{
    static fake_modem_t fm;
    link_t l;
    link_frame_t f;
    char buf[256];
    FILE *tr = tmpfile();
    fake_modem_init(&fm);
    link_init(&l, &fm.t, tr);
    CHECK(link_request(&l, 0, REQ_GAIN, 1, KISS_HW_GET_INPUT_GAIN, -1, &f, 1000) == LINK_OK);
    read_back(tr, buf, sizeof buf);
    CHECK(strstr(buf, "> 06 0D\n") != NULL);
    CHECK(strstr(buf, "< 06 0D 00 00\n") != NULL);
    fclose(tr);
}

static void test_queue_keeps_replies(void)
{
    /* Nine data frames and a reply arrive before link_next is called: nothing is lost. */
    static fake_modem_t fm;
    link_t l;
    link_frame_t f;
    fake_modem_init(&fm);
    const uint8_t ui[] = {1, 2, 3};
    for (int i = 0; i < 9; i++) {
        fake_modem_push_data(&fm, 0, ui, sizeof ui, 0);
    }
    link_init(&l, &fm.t, NULL);
    CHECK(link_request(&l, 0, REQ_GAIN, 1, KISS_HW_GET_INPUT_GAIN, -1, &f, 1000) == LINK_OK);
    CHECK(link_skipped_data(&l) == 9);
}

static void test_link_next_data(void)
{
    static fake_modem_t fm;
    link_t l;
    link_frame_t f;
    fake_modem_init(&fm);
    const uint8_t ui[] = {0xC0, 0xDB, 0x42};
    fake_modem_push_data(&fm, 0, ui, sizeof ui, 300);
    link_init(&l, &fm.t, NULL);
    CHECK(link_next(&l, &f, 200) == LINK_TIMEOUT);
    CHECK(link_next(&l, &f, 200) == LINK_OK);
    CHECK(frame_is(&f, 0, KISS_CMD_DATA, ui, sizeof ui));
    CHECK(fm.now == 300);
}

static void test_fake_level_and_stats(void)
{
    static fake_modem_t fm;
    link_t l;
    link_frame_t f;
    fake_modem_init(&fm);
    link_init(&l, &fm.t, NULL);
    /* Poll: 04 00 at once, then the level frame 100 ms later. */
    const uint8_t poll[] = {KISS_HW_POLL_INPUT_LEVEL};
    CHECK(link_send_hw(&l, 0, poll, 1) == LINK_OK);
    CHECK(link_next(&l, &f, 1000) == LINK_OK && f.len == 2 && f.data[0] == 0x04);
    CHECK(link_next(&l, &f, 1000) == LINK_OK && f.len == 9);
    const uint8_t lvl[] = {0x04, 0x7F, 0xF8, 0x80, 0x00, 0x40, 0x00, 0xBF, 0xF8};
    CHECK(frame_is(&f, 0, KISS_CMD_SETHW, lvl, sizeof lvl));
    /* Statistics: chunks of 40 records, plus a trailing empty frame if exact multiple of 40. */
    const uint8_t get[] = {KISS_HW_STATS, 0x01};
    int total = TNC_STAT_COUNT - 1;
    int first = 1;
    CHECK(link_request(&l, 0, get, 2, KISS_HW_STATS, 0x01, &f, 1000) == LINK_OK);
    while (first <= total) {
        int chunk = (total - first + 1 > 40) ? 40 : (total - first + 1);
        CHECK(f.len == (size_t)(2 + chunk * 5) && f.data[2] == (uint8_t)first &&
              f.data[f.len - 5] == (uint8_t)(first + chunk - 1));
        if (first == 1) {
            CHECK(f.data[6] == 10);
        }
        first += chunk;
        if (first <= total) {
            CHECK(link_wait_hw(&l, 0, KISS_HW_STATS, 0x01, &f, 1000) == LINK_OK);
        }
    }
    if (total % 40 == 0) { /* last frame full: an empty frame ends the reply */
        CHECK(link_wait_hw(&l, 0, KISS_HW_STATS, 0x01, &f, 1000) == LINK_OK && f.len == 2);
    }
    /* Tone bumps tx_tones; no reply. */
    const uint8_t mark[] = {KISS_HW_SEND_MARK};
    CHECK(link_send_hw(&l, 0, mark, 1) == LINK_OK);
    CHECK(fm.stats[14] == 141);
    CHECK(link_next(&l, &f, 500) == LINK_TIMEOUT);
}

/* A transport that returns one preset blob in a single read, then times out. */
typedef struct {
    transport_t t;
    uint8_t blob[1024];
    size_t len;
    uint64_t now;
} blob_t;

static int blob_write(transport_t *t, const uint8_t *buf, size_t n)
{
    (void)t, (void)buf, (void)n;
    return 0;
}

static long blob_read(transport_t *t, uint8_t *buf, size_t max, int timeout_ms)
{
    blob_t *b = (blob_t *)t;
    if (b->len == 0) {
        b->now += (uint64_t)timeout_ms;
        return 0;
    }
    size_t n = b->len < max ? b->len : max;
    memcpy(buf, b->blob, n);
    memmove(b->blob, b->blob + n, b->len - n);
    b->len -= n;
    return (long)n;
}

static uint64_t blob_now(transport_t *t)
{
    return ((blob_t *)t)->now;
}

static void test_burst_read_loses_nothing(void)
{
    /* Twelve data frames and then the reply arrive in one read: more than the queue holds. */
    static blob_t b;
    link_t l;
    link_frame_t f;
    memset(&b, 0, sizeof b);
    b.t = (transport_t){blob_write, blob_read, blob_now, NULL};
    const uint8_t ui[] = {0xC0, 7, 8};
    for (int i = 0; i < 12; i++) {
        b.len += kiss_encode(0, ui, sizeof ui, &b.blob[b.len], sizeof b.blob - b.len);
    }
    const uint8_t rep[] = {0x0D, 0x00, 0x02};
    b.len += kiss_encode_cmd(0x06, rep, sizeof rep, &b.blob[b.len], sizeof b.blob - b.len);
    link_init(&l, &b.t, NULL);
    for (int i = 0; i < 12; i++) {
        CHECK(link_next(&l, &f, 1000) == LINK_OK && frame_is(&f, 0, KISS_CMD_DATA, ui, sizeof ui));
    }
    CHECK(link_next(&l, &f, 1000) == LINK_OK);
    CHECK(frame_is(&f, 0, KISS_CMD_SETHW, rep, sizeof rep));
    CHECK(link_skipped_data(&l) == 0);
}

/* Collect frames until a timeout of `gap` ms; returns the count. */
static int collect(link_t *l, link_frame_t *out, int max, int gap)
{
    int n = 0;
    link_frame_t f;
    while (link_next(l, &f, gap) == LINK_OK) {
        if (n < max) {
            out[n] = f;
        }
        n++;
    }
    return n;
}

static void test_fake_get_all(void)
{
    static fake_modem_t fm;
    static link_frame_t fr[32];
    link_t l;
    fake_modem_init(&fm);
    link_init(&l, &fm.t, NULL);
    const uint8_t req[] = {KISS_HW_GET_ALL_VALUES};
    CHECK(link_send_hw(&l, 0, req, 1) == LINK_OK);
    int n = collect(&l, fr, 32, 200);
    CHECK(n == 22);
    const uint8_t order[] = {0x7B, 0x28, 0x29, 0x2F, 0x0C, 0x1B, 0x0D, 0x19, 0x21, 0x22, 0x23,
                             0x24, 0x25, 0x50, 0x52, 0x7E, 0x7C, 0x7D, 0x79, 0x7A, 0xC1, 0xC1};
    for (int i = 0; i < n && i < 22; i++) {
        CHECK(fr[i].port == 0 && fr[i].cmd == KISS_CMD_SETHW && fr[i].data[0] == order[i]);
    }
    const uint8_t serial[] = "\x2F" "0123456789ABCDEF01234567";
    CHECK(frame_is(&fr[3], 0, KISS_CMD_SETHW, serial, 25));
    const uint8_t type[] = {0xC1, 0x81, 0x01}, types[] = {0xC1, 0x83, 0x01, 0x02, 0x03, 0x04};
    CHECK(frame_is(&fr[20], 0, KISS_CMD_SETHW, type, sizeof type));
    CHECK(frame_is(&fr[21], 0, KISS_CMD_SETHW, types, sizeof types));
    const uint8_t mintw[] = {0x79, 0xFD}, maxg[] = {0x7D, 0x00, 0x04};
    CHECK(frame_is(&fr[18], 0, KISS_CMD_SETHW, mintw, sizeof mintw));
    CHECK(frame_is(&fr[17], 0, KISS_CMD_SETHW, maxg, sizeof maxg));
}

static void check_set(link_t *l, const uint8_t *req, size_t n, const uint8_t *want, size_t wn,
                      int line)
{
    link_frame_t f;
    int st = link_request(l, 0, req, n, want[0], -1, &f, 1000);
    if (st != LINK_OK || !frame_is(&f, 0, KISS_CMD_SETHW, want, wn)) {
        printf("%s:%d: SET reply mismatch (status %d)\n", __FILE__, line, st);
        g_failures++;
    }
}

#define CHECK_SET(req, want) check_set(&l, req, sizeof req, want, sizeof want, __LINE__)

static void test_fake_sets_clamp(void)
{
    static fake_modem_t fm;
    link_t l;
    link_frame_t f;
    fake_modem_init(&fm);
    link_init(&l, &fm.t, NULL);
    const uint8_t gain9[] = {0x02, 0x00, 0x09}, gain_r4[] = {0x0D, 0x00, 0x04};
    CHECK_SET(gain9, gain_r4);
    fm.clamp_gain_max = 2;
    const uint8_t gain3[] = {0x02, 0x00, 0x03}, gain_r2[] = {0x0D, 0x00, 0x02};
    CHECK_SET(gain3, gain_r2);
    CHECK(fm.input_gain == 2);
    const uint8_t og[] = {0x01, 0x01, 0x00}, og_r[] = {0x0C, 0x00, 0xFF};
    CHECK_SET(og, og_r);
    const uint8_t ot[] = {0x1A, 200}, ot_r[] = {0x1B, 100};
    CHECK_SET(ot, ot_r);
    const uint8_t it[] = {0x18, 0xF6}, it_r[] = {0x19, 0xFD};
    CHECK_SET(it, it_r);
    CHECK(fm.input_twist == -3);
    const uint8_t pa[] = {0x51, 5}, pa_r[] = {0x52, 1};
    CHECK_SET(pa, pa_r);
    /* Short SET, tone stop, reset, PTT channel and unknown: no reply. */
    const uint8_t quiet[][2] = {{0x02, 0}, {0x0A, 0}, {0x0B, 0}, {0x4F, 0}, {0x99, 0}};
    for (size_t i = 0; i < 5; i++) {
        CHECK(link_send_hw(&l, 0, quiet[i], 1) == LINK_OK);
    }
    CHECK(link_next(&l, &f, 500) == LINK_TIMEOUT);
    CHECK(fake_modem_count_sent(&fm, KISS_CMD_SETHW, 0x4F) == 1);
}

static void test_fake_timed_replies(void)
{
    static fake_modem_t fm;
    link_t l;
    link_frame_t f;
    fake_modem_init(&fm);
    link_init(&l, &fm.t, NULL);
    /* Adjust: 0D 00 03 after 2 s, then the save 50 ms later. */
    const uint8_t adj[] = {KISS_HW_ADJUST_INPUT_LEVELS};
    CHECK(link_request(&l, 0, adj, 1, KISS_HW_GET_INPUT_GAIN, -1, &f, 3000) == LINK_OK);
    CHECK(fm.now == 2000 && f.len == 3 && f.data[2] == 3);
    CHECK(link_wait_hw(&l, 0, KISS_HW_OK, KISS_HW_SAVE_EEPROM_SETTINGS, &f, 1000) == LINK_OK);
    CHECK(fm.now == 2050);
    /* Twist after 5 s, no signal. */
    const uint8_t tw[] = {KISS_HW_POLL_INPUT_TWIST}, tw_r[] = {0x2C, 0x80, 0x00, 0x80, 0x00};
    CHECK(link_request(&l, 0, tw, 1, KISS_HW_POLL_INPUT_TWIST, -1, &f, 4000) == LINK_TIMEOUT);
    CHECK(link_wait_hw(&l, 0, KISS_HW_POLL_INPUT_TWIST, -1, &f, 2000) == LINK_OK);
    CHECK(frame_is(&f, 0, KISS_CMD_SETHW, tw_r, sizeof tw_r));
    CHECK(fm.now == 2050 + 5000);
    /* Save after 20 ms; a failing save never answers. */
    const uint8_t save[] = {KISS_HW_SAVE};
    uint64_t t0 = fm.now;
    CHECK(link_request(&l, 0, save, 1, KISS_HW_OK, KISS_HW_SAVE_EEPROM_SETTINGS, &f, 1000) ==
          LINK_OK);
    CHECK(fm.now == t0 + 20);
    fm.save_fails = true;
    CHECK(link_request(&l, 0, save, 1, KISS_HW_OK, -1, &f, 1000) == LINK_TIMEOUT);
    /* Adjust without a result: no reply. */
    fm.adjust_result = -1;
    CHECK(link_request(&l, 0, adj, 1, KISS_HW_GET_INPUT_GAIN, -1, &f, 3000) == LINK_TIMEOUT);
    /* Reply delay applies to every reply. */
    fm.reply_delay_ms = 300;
    t0 = fm.now;
    CHECK(link_request(&l, 0, REQ_GAIN, 1, KISS_HW_GET_INPUT_GAIN, -1, &f, 1000) == LINK_OK);
    CHECK(fm.now == t0 + 300);
}

static void test_fake_stream(void)
{
    static fake_modem_t fm;
    link_t l;
    link_frame_t f;
    fake_modem_init(&fm);
    link_init(&l, &fm.t, NULL);
    const uint8_t st[] = {KISS_HW_STREAM_INPUT_LEVEL};
    CHECK(link_send_hw(&l, 0, st, 1) == LINK_OK);
    for (int i = 1; i <= 3; i++) {
        CHECK(link_next(&l, &f, 1000) == LINK_OK);
        CHECK(f.port == 0 && f.len == 9 && f.data[0] == 0x04 && fm.now == (uint64_t)(100 * i));
    }
    /* Any SetHardware frame stops the stream and is answered. */
    CHECK(link_request(&l, 0, REQ_GAIN, 1, KISS_HW_GET_INPUT_GAIN, -1, &f, 1000) == LINK_OK);
    CHECK(link_next(&l, &f, 1000) == LINK_TIMEOUT);
}

static void test_fake_stats_reset_and_format(void)
{
    static fake_modem_t fm;
    link_t l;
    link_frame_t f;
    fake_modem_init(&fm);
    fm.nstats = 40;
    fm.stats[7] = 0xDBC0C0DB;
    link_init(&l, &fm.t, NULL);
    const uint8_t get[] = {KISS_HW_STATS, 0x01};
    CHECK(link_request(&l, 0, get, 2, KISS_HW_STATS, 0x01, &f, 1000) == LINK_OK);
    CHECK(f.len == 2 + 40 * 5);
    CHECK(f.data[2 + 6 * 5] == 7 && f.data[3 + 6 * 5] == 0xDB && f.data[4 + 6 * 5] == 0xC0 &&
          f.data[5 + 6 * 5] == 0xC0 && f.data[6 + 6 * 5] == 0xDB);
    CHECK(link_next(&l, &f, 500) == LINK_OK && f.len == 2); /* full frame: an empty one ends it */
    CHECK(link_next(&l, &f, 500) == LINK_TIMEOUT);
    const uint8_t rst[] = {KISS_HW_STATS, 0x02};
    CHECK(link_request(&l, 0, rst, 2, KISS_HW_STATS, 0x02, &f, 1000) == LINK_OK);
    CHECK(fm.stats[7] == 0 && fm.stats[1] == 10); /* counter cleared, gauge kept */
    fm.stats_format = 2;
    const uint8_t ver[] = {KISS_HW_STATS, 0x00};
    CHECK(link_request(&l, 0, ver, 2, KISS_HW_STATS, 0x00, &f, 1000) == LINK_OK);
    CHECK(f.len == 3 && f.data[2] == 2);
}

static void test_device_check_ok(void)
{
    static fake_modem_t fm;
    link_t l;
    device_info_t info;
    char buf[256];
    FILE *err = tmpfile();
    fake_modem_init(&fm);
    link_init(&l, &fm.t, NULL);
    CHECK(device_check(&l, &info, 1000, err, "COM9") == DIGMO_EXIT_OK);
    CHECK(strcmp(info.hw, "DIGMO.TNC.V.1.0") == 0);
    CHECK(strcmp(info.fw, KISS_HW_FW_VERSION) == 0);
    read_back(err, buf, sizeof buf);
    CHECK(buf[0] == '\0');
    fclose(err);
}

static void test_device_not_digmo(void)
{
    static fake_modem_t fm;
    link_t l;
    device_info_t info;
    fake_modem_init(&fm);
    strcpy(fm.hw, "TNC3 2.1.1");
    link_init(&l, &fm.t, NULL);
    CHECK(device_check(&l, &info, 1000, NULL, "COM9") == DIGMO_EXIT_NOT_DIGMO);
    CHECK(device_check(&l, &info, 1000, NULL, "COM9") == 4);
    CHECK(strcmp(info.hw, "TNC3 2.1.1") == 0);
}

static void test_device_fw_warning(void)
{
    static fake_modem_t fm;
    link_t l;
    device_info_t info;
    char buf[256];
    FILE *err = tmpfile();
    fake_modem_init(&fm);
    strcpy(fm.fw, "0.9.0");
    link_init(&l, &fm.t, NULL);
    CHECK(device_check(&l, &info, 1000, err, "COM9") == 0);
    read_back(err, buf, sizeof buf);
    CHECK(strstr(buf, "firmware 0.9.0") != NULL);
    CHECK(strstr(buf, KISS_HW_FW_VERSION) != NULL);
    fclose(err);
}

static void test_device_timeout(void)
{
    static fake_modem_t fm;
    link_t l;
    device_info_t info;
    fake_modem_init(&fm);
    fm.mute = true;
    link_init(&l, &fm.t, NULL);
    CHECK(device_check(&l, &info, 500, NULL, "COM9") == DIGMO_EXIT_TIMEOUT);
}

static void test_device_drain(void)
{
    static fake_modem_t fm;
    link_t l;
    link_frame_t f;
    device_info_t info;
    fake_modem_init(&fm);
    const uint8_t ui[] = {0x82, 0xA0, 0x88};
    fake_modem_push_data(&fm, 0, ui, sizeof ui, 0);
    link_init(&l, &fm.t, NULL);
    CHECK(device_check(&l, &info, 1000, NULL, "COM9") == DIGMO_EXIT_OK);
    CHECK(fm.now >= 100);
    CHECK(link_skipped_data(&l) == 0); /* drained, not skipped while waiting */
    CHECK(link_next(&l, &f, 200) == LINK_TIMEOUT);
}

int main(void)
{
    test_request_reply();
    test_skips_data();
    test_escaped_reply();
    test_timeout();
    test_io_error_exit2();
    test_interrupt();
    test_wait_second_byte_and_port();
    test_send_param();
    test_trace();
    test_queue_keeps_replies();
    test_link_next_data();
    test_fake_level_and_stats();
    test_burst_read_loses_nothing();
    test_fake_get_all();
    test_fake_sets_clamp();
    test_fake_timed_replies();
    test_fake_stream();
    test_fake_stats_reset_and_format();
    test_device_check_ok();
    test_device_not_digmo();
    test_device_fw_warning();
    test_device_timeout();
    test_device_drain();
    if (g_failures != 0) {
        printf("%d failure(s)\n", g_failures);
        return 1;
    }
    printf("test_link: all passed\n");
    return 0;
}
