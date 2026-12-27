#include "link.h"

#include <string.h>

#include "interrupt.h"

static void trace_frame(const link_t *l, char dir, uint8_t cb, const uint8_t *data, size_t n)
{
    if (l->trace == NULL) {
        return;
    }
    fprintf(l->trace, "%c %02X", dir, cb);
    for (size_t i = 0; i < n; i++) {
        fprintf(l->trace, " %02X", data[i]);
    }
    fputc('\n', l->trace);
    fflush(l->trace);
}

/* Queue a decoded frame. The feed loop never lets the queue overflow; if it ever does, the
 * oldest data frame goes first (counted as skipped), and a reply is dropped only when no data
 * frame is queued. */
static void push(link_t *l, uint8_t port, uint8_t cmd, const uint8_t *data, size_t len)
{
    trace_frame(l, '<', (uint8_t)(port << 4 | cmd), data, len);
    if (l->q_count == LINK_QUEUE) {
        unsigned victim = LINK_QUEUE;
        for (unsigned i = 0; i < l->q_count; i++) {
            unsigned k = (l->q_head + i) % LINK_QUEUE;
            if (l->q[k].cmd == KISS_CMD_DATA) {
                victim = i;
                break;
            }
        }
        if (victim == LINK_QUEUE) {
            if (cmd == KISS_CMD_DATA) {
                l->skipped_data++;
                return; /* the new data frame is the only one that may go */
            }
            victim = 0;
        } else {
            l->skipped_data++;
        }
        for (unsigned i = victim; i + 1 < l->q_count; i++) {
            l->q[(l->q_head + i) % LINK_QUEUE] = l->q[(l->q_head + i + 1) % LINK_QUEUE];
        }
        l->q_count--;
    }
    link_frame_t *f = &l->q[(l->q_head + l->q_count) % LINK_QUEUE];
    f->port = port;
    f->cmd = cmd;
    f->len = len;
    memcpy(f->data, data, len);
    l->q_count++;
}

static void on_data(void *ctx, uint8_t port, const uint8_t *data, size_t len)
{
    push(ctx, port, KISS_CMD_DATA, data, len);
}

static void on_hw(void *ctx, uint8_t port, const uint8_t *data, size_t len)
{
    push(ctx, port, KISS_CMD_SETHW, data, len);
}

void link_init(link_t *l, transport_t *t, FILE *trace)
{
    memset(l, 0, sizeof *l);
    l->t = t;
    l->trace = trace;
    kiss_dec_init(&l->dec, on_data, l);
    kiss_dec_set_hw(&l->dec, on_hw, l);
}

static int send_cmd(link_t *l, uint8_t cb, const uint8_t *data, size_t n)
{
    uint8_t buf[KISS_ENC_MAX];
    size_t len = kiss_encode_cmd(cb, data, n, buf, sizeof buf);
    if (len == 0) {
        return LINK_IO;
    }
    trace_frame(l, '>', cb, data, n);
    return l->t->write(l->t, buf, len) == 0 ? LINK_OK : LINK_IO;
}

int link_send_hw(link_t *l, uint8_t port, const uint8_t *data, size_t n)
{
    return send_cmd(l, (uint8_t)(port << 4 | KISS_CMD_SETHW), data, n);
}

int link_send_param(link_t *l, uint8_t port, uint8_t cmd, uint8_t value)
{
    return send_cmd(l, (uint8_t)(port << 4 | (cmd & 0x0Fu)), &value, 1);
}

/* Feed buffered bytes one at a time while the queue has room (a byte completes at most one
 * frame), so nothing is lost when a single read brings many frames. */
static void feed(link_t *l)
{
    while (l->rx_off < l->rx_len && l->q_count < LINK_QUEUE) {
        kiss_dec_feed(&l->dec, &l->rx[l->rx_off++], 1);
    }
    if (l->rx_off == l->rx_len) {
        l->rx_off = l->rx_len = 0;
    }
}

static void pop(link_t *l, link_frame_t *f)
{
    *f = l->q[l->q_head];
    l->q_head = (l->q_head + 1) % LINK_QUEUE;
    l->q_count--;
}

int link_next(link_t *l, link_frame_t *f, int timeout_ms)
{
    uint64_t deadline = l->t->now_ms(l->t) + (uint64_t)(timeout_ms > 0 ? timeout_ms : 0);
    bool first = true;
    for (;;) {
        feed(l);
        if (l->q_count > 0) {
            pop(l, f);
            return LINK_OK;
        }
        if (digmo_interrupted) {
            return LINK_INTR;
        }
        uint64_t now = l->t->now_ms(l->t);
        if (now >= deadline && !first) {
            return LINK_TIMEOUT;
        }
        first = false;
        int wait = now >= deadline ? 0 : (int)(deadline - now);
        long n = l->t->read(l->t, l->rx, sizeof l->rx, wait);
        if (n < 0) {
            return LINK_IO;
        }
        l->rx_off = 0;
        l->rx_len = (size_t)n;
    }
}

int link_wait_hw(link_t *l, uint8_t port, uint8_t first, int second, link_frame_t *f,
                 int timeout_ms)
{
    uint64_t deadline = l->t->now_ms(l->t) + (uint64_t)(timeout_ms > 0 ? timeout_ms : 0);
    for (;;) {
        uint64_t now = l->t->now_ms(l->t);
        int wait = now >= deadline ? 0 : (int)(deadline - now);
        int st = link_next(l, f, wait);
        if (st != LINK_OK) {
            return st;
        }
        if (f->cmd == KISS_CMD_DATA) {
            l->skipped_data++;
            continue;
        }
        if (f->cmd == KISS_CMD_SETHW && f->port == port && f->len >= 1 && f->data[0] == first &&
            (second < 0 || (f->len >= 2 && f->data[1] == (uint8_t)second))) {
            return LINK_OK;
        }
    }
}

int link_request(link_t *l, uint8_t port, const uint8_t *req, size_t n, uint8_t first,
                 int second, link_frame_t *f, int timeout_ms)
{
    int st = link_send_hw(l, port, req, n);
    if (st != LINK_OK) {
        return st;
    }
    return link_wait_hw(l, port, first, second, f, timeout_ms);
}

void link_drain(link_t *l, int ms)
{
    link_frame_t f;
    uint64_t deadline = l->t->now_ms(l->t) + (uint64_t)(ms > 0 ? ms : 0);
    for (;;) {
        uint64_t now = l->t->now_ms(l->t);
        if (now >= deadline) {
            return;
        }
        if (link_next(l, &f, (int)(deadline - now)) != LINK_OK) {
            return;
        }
    }
}

uint32_t link_skipped_data(const link_t *l)
{
    return l->skipped_data;
}
