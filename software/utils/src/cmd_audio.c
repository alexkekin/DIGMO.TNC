#include "cmd_audio.h"

#include <math.h>

#include "cmd_diag.h"
#include "cmd_stats.h"
#include "device.h"
#include "digmo.h"
#include "interrupt.h"
#include "kiss_hw.h"
#include "tnc_stat_ids.h"
#include "values.h"

#define TONE_CHECK_MS    1200 /* firmware refreshes tx_tones once per second */
#define LEVEL_DATA_LEN   9u /* 04 + four 16-bit values */

static int send1(link_t *l, uint8_t port, uint8_t sub)
{
    return link_send_hw(l, port, &sub, 1);
}

static void print_level(FILE *out, const link_frame_t *f)
{
    const uint8_t *d = f->data;
    uint16_t vpp = (uint16_t)(d[1] << 8 | d[2]);
    uint16_t avg = (uint16_t)(d[3] << 8 | d[4]);
    uint16_t mn = (uint16_t)(d[5] << 8 | d[6]);
    uint16_t mx = (uint16_t)(d[7] << 8 | d[8]);
    fprintf(out, "Vpp %.1f %% FS (%.1f dBFS)  avg %u  min %u  max %u\n", values_level_pct(vpp),
            values_level_dbfs(vpp), (unsigned)avg, (unsigned)mn, (unsigned)mx);
    fflush(out);
}

/* Next level frame (04 with 8 value bytes); the early "04 00" reply is skipped. */
static int next_level(link_t *l, link_frame_t *f, int timeout_ms)
{
    uint64_t end = l->t->now_ms(l->t) + (uint64_t)timeout_ms;
    for (;;) {
        uint64_t now = l->t->now_ms(l->t);
        int st = link_wait_hw(l, 0, KISS_HW_POLL_INPUT_LEVEL, -1, f,
                              now >= end ? 0 : (int)(end - now));
        if (st != LINK_OK || f->len >= LEVEL_DATA_LEN) {
            return st;
        }
    }
}

int cmd_level(link_t *l, const cmd_ctx_t *c, FILE *out, bool stream)
{
    link_frame_t f;
    int st = send1(l, 0, stream ? KISS_HW_STREAM_INPUT_LEVEL : KISS_HW_POLL_INPUT_LEVEL);
    if (st != LINK_OK) {
        return link_status_to_exit(st);
    }
    if (!stream) {
        st = next_level(l, &f, c->timeout_ms);
        if (st != LINK_OK) {
            if (st == LINK_TIMEOUT && diag_safe_hint(l, c, out)) {
                return DIGMO_EXIT_TIMEOUT;
            }
            return link_status_to_exit(st);
        }
        print_level(out, &f);
        return DIGMO_EXIT_OK;
    }
    for (;;) {
        st = next_level(l, &f, c->timeout_ms);
        if (st == LINK_OK) {
            print_level(out, &f);
            continue;
        }
        if (st == LINK_INTR) {
            /* stop request only; no reply is awaited once interrupted */
            return send1(l, 0, KISS_HW_GET_INPUT_GAIN) == LINK_IO ? DIGMO_EXIT_PORT
                                                                  : DIGMO_EXIT_OK;
        }
        /* timeout or I/O error: still stop the stream (best effort) */
        send1(l, 0, KISS_HW_GET_INPUT_GAIN);
        if (st == LINK_TIMEOUT && diag_safe_hint(l, c, out)) {
            return DIGMO_EXIT_TIMEOUT;
        }
        return link_status_to_exit(st);
    }
}

static int interrupted_msg(link_t *l, FILE *out)
{
    l->explained = true;
    fprintf(out, "interrupted; the modem finishes the adjustment and saves on its own\n");
    return DIGMO_EXIT_TIMEOUT;
}

int cmd_adjust(link_t *l, const cmd_ctx_t *c, FILE *out)
{
    link_frame_t f;
    const uint8_t get = KISS_HW_GET_INPUT_GAIN;
    int st = link_request(l, 0, &get, 1, KISS_HW_GET_INPUT_GAIN, -1, &f, c->timeout_ms);
    if (st == LINK_OK && f.len < 3) {
        l->explained = true;
        fprintf(stderr, "digmo: short reply from the modem (input gain)\n");
        return DIGMO_EXIT_TIMEOUT;
    }
    if (st != LINK_OK) {
        return link_status_to_exit(st);
    }
    int old = f.data[2];

    st = send1(l, 0, KISS_HW_ADJUST_INPUT_LEVELS);
    if (st == LINK_OK) {
        st = link_wait_hw(l, 0, KISS_HW_GET_INPUT_GAIN, -1, &f, c->adjust_timeout_ms);
    }
    if (st == LINK_INTR) {
        return interrupted_msg(l, out);
    }
    if (st == LINK_TIMEOUT) {
        l->explained = true;
        if (diag_safe_hint(l, c, out)) {
            return DIGMO_EXIT_TIMEOUT;
        }
        fprintf(out, "no reply to the automatic gain request: the modem is transmitting, a "
                     "measurement is running or the command was dropped (see stats "
                     "adjust_ignored id 25, adjust_silent id 53, hw_ops_dropped id 47)\n");
        return DIGMO_EXIT_TIMEOUT;
    }
    if (st != LINK_OK) {
        return link_status_to_exit(st);
    }
    int now = f.len >= 3 ? f.data[2] : old;
    if (now == old) {
        fprintf(out, "input gain %d unchanged (silent input? see stats adjust_silent)\n", now);
    } else {
        fprintf(out, "input gain %d -> %d\n", old, now);
    }

    st = link_wait_hw(l, 0, KISS_HW_OK, KISS_HW_SAVE_EEPROM_SETTINGS, &f, c->save_timeout_ms);
    if (st == LINK_OK) {
        fprintf(out, "saved\n");
        return DIGMO_EXIT_OK;
    }
    if (st == LINK_INTR) {
        return interrupted_msg(l, out);
    }
    if (st == LINK_TIMEOUT) {
        l->explained = true;
        fprintf(out, "save still pending on the modem (see stats save_errors, id 52)\n");
        return DIGMO_EXIT_TIMEOUT;
    }
    return link_status_to_exit(st);
}

int cmd_twist(link_t *l, const cmd_ctx_t *c, FILE *out)
{
    link_frame_t f;
    int st = send1(l, 0, KISS_HW_POLL_INPUT_TWIST);
    if (st == LINK_OK) {
        st = link_wait_hw(l, 0, KISS_HW_POLL_INPUT_TWIST, -1, &f, c->twist_timeout_ms);
    }
    if (st == LINK_INTR) {
        l->explained = true;
        fprintf(out, "interrupted; the modem finishes the measurement on its own\n");
        return DIGMO_EXIT_TIMEOUT;
    }
    if (st == LINK_TIMEOUT && diag_safe_hint(l, c, out)) {
        return DIGMO_EXIT_TIMEOUT;
    }
    if (st != LINK_OK) {
        return link_status_to_exit(st);
    }
    if (f.len < 5) {
        l->explained = true;
        fprintf(stderr, "digmo: short reply from the modem (input twist)\n");
        return DIGMO_EXIT_TIMEOUT;
    }
    int16_t mark = (int16_t)(f.data[1] << 8 | f.data[2]);
    int16_t space = (int16_t)(f.data[3] << 8 | f.data[4]);
    if ((uint16_t)mark == 0x8000u && (uint16_t)space == 0x8000u) {
        fprintf(out, "no 1200 baud signal heard\n");
        return DIGMO_EXIT_OK;
    }
    double m = values_twist_db(mark), s = values_twist_db(space);
    double r = round(m - s);
    int t = r < -3 ? -3 : r > 9 ? 9 : (int)r;
    fprintf(out, "mark %.1f dB, space %.1f dB -> set input-twist=%d\n", m, s, t);
    return DIGMO_EXIT_OK;
}

/* Value of statistic id; *rc is the fetch result; false if the fetch failed or id is missing. */
static bool stat_value(link_t *l, const cmd_ctx_t *c, uint8_t id, uint32_t *v, int *rc)
{
    static stat_rec_t r[256];
    size_t n = 0;
    *rc = stats_fetch(l, c, r, 256, &n);
    if (*rc != DIGMO_EXIT_OK) {
        return false;
    }
    for (size_t i = 0; i < n; i++) {
        if (r[i].id == id) {
            *v = r[i].value;
            return true;
        }
    }
    return false;
}

/* Wait ms ignoring frames: LINK_OK, LINK_INTR or LINK_IO. */
static int wait_ms(link_t *l, int ms)
{
    uint64_t end = l->t->now_ms(l->t) + (uint64_t)ms;
    link_frame_t f;
    for (;;) {
        uint64_t now = l->t->now_ms(l->t);
        if (now >= end) {
            return LINK_OK;
        }
        int st = link_next(l, &f, (int)(end - now));
        if (st == LINK_INTR || st == LINK_IO) {
            return st;
        }
    }
}

int cmd_tone(link_t *l, const cmd_ctx_t *c, FILE *out, tone_t tone, int time_s)
{
    static const uint8_t sub[] = {KISS_HW_SEND_MARK, KISS_HW_SEND_SPACE, KISS_HW_SEND_BOTH,
                                  KISS_HW_STOP_TX};
    if (tone == TONE_STOP) {
        return link_status_to_exit(send1(l, 0, KISS_HW_STOP_TX));
    }
    uint32_t before = 0, after = 0;
    int rc;
    bool have_before = stat_value(l, c, TNC_STAT_TX_TONES, &before, &rc);
    if (rc != DIGMO_EXIT_OK) {
        return rc;
    }
    int st = send1(l, 0, sub[tone]);
    if (st != LINK_OK) {
        return link_status_to_exit(st);
    }
    /* From here on every path sends the stop frame exactly once, without waiting for a reply.
     * The firmware refreshes the tone counter once per second, so the check reads it
     * TONE_CHECK_MS after the tone frame; with a shorter --time the stop goes out first. */
    int total_ms = time_s * 1000;
    bool stopped = false;
    if (total_ms < TONE_CHECK_MS) {
        st = wait_ms(l, total_ms);
        stopped = true;
        if (send1(l, 0, KISS_HW_STOP_TX) == LINK_IO) {
            st = LINK_IO;
        }
        if (st == LINK_OK) {
            st = wait_ms(l, TONE_CHECK_MS - total_ms);
        }
    } else {
        st = wait_ms(l, TONE_CHECK_MS);
    }
    if (st == LINK_OK && have_before) {
        bool have_after = stat_value(l, c, TNC_STAT_TX_TONES, &after, &rc);
        if (rc != DIGMO_EXIT_OK) {
            if (!stopped) {
                send1(l, 0, KISS_HW_STOP_TX);
            }
            return digmo_interrupted ? DIGMO_EXIT_OK : rc;
        }
        if (have_after && after == before) {
            bool safe = diag_safe_hint(l, c, out); /* before the stop frame: it stays the last one sent */
            if (!stopped) {
                send1(l, 0, KISS_HW_STOP_TX);
            }
            l->explained = true;
            if (!safe) {
                fprintf(out, "tone ignored: frames are being sent\n");
            }
            return DIGMO_EXIT_TIMEOUT;
        }
    }
    if (stopped) {
        return st == LINK_IO ? DIGMO_EXIT_PORT : DIGMO_EXIT_OK;
    }
    if (st == LINK_OK && !digmo_interrupted) {
        st = wait_ms(l, total_ms - TONE_CHECK_MS);
    }
    int stop = send1(l, 0, KISS_HW_STOP_TX);
    return st == LINK_IO || stop == LINK_IO ? DIGMO_EXIT_PORT : DIGMO_EXIT_OK;
}

int cmd_meter(link_t *l, const cmd_ctx_t *c, FILE *out, FILE *err, meter_action_t act)
{
    uint8_t sub = KISS_HW_METER_GET;
    if (act == METER_ON) {
        sub = KISS_HW_METER_START;
    } else if (act == METER_OFF) {
        sub = KISS_HW_METER_STOP;
    }
    const uint8_t req[2] = {KISS_HW_METER, sub};
    link_frame_t f;
    int st = link_request(l, 0, req, sizeof req, KISS_HW_METER, sub, &f, c->timeout_ms);
    if (st != LINK_OK) {
        if (st == LINK_TIMEOUT && diag_safe_hint(l, c, out)) {
            return DIGMO_EXIT_TIMEOUT;
        }
        return link_status_to_exit(st);
    }
    if (f.len < 3u) {
        l->explained = true;
        fprintf(err, "digmo: short meter reply\n");
        return DIGMO_EXIT_FIRMWARE;
    }
    switch (f.data[2]) {
    case KISS_HW_METER_OFF:
        fprintf(out, "meter off\n");
        return DIGMO_EXIT_OK;
    case KISS_HW_METER_ON:
        fprintf(out, "meter on\n");
        return DIGMO_EXIT_OK;
    case KISS_HW_METER_BUSY:
        l->explained = true;
        fprintf(err, "digmo: modem is busy\n");
        return DIGMO_EXIT_TIMEOUT;
    default:
        l->explained = true;
        fprintf(err, "digmo: unknown meter status %u\n", (unsigned)f.data[2]);
        return DIGMO_EXIT_FIRMWARE;
    }
}
