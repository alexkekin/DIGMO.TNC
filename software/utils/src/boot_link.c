#include "boot_link.h"

#include <stdbool.h>
#include <string.h>

#include "boot_proto.h"
#include "interrupt.h"

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void wr32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

/* Sends the request, then waits for a reply frame with the same cmd. On LINK_OK the decoder
   holds it (d->buf, d->len; payload[0] = status, len >= 1). */
static int exchange(transport_t *t, boot_dec_t *d, uint8_t cmd, const uint8_t *pl, uint16_t n,
                    int timeout_ms)
{
    uint8_t frame[BOOT_MAX_PAYLOAD + 8];
    size_t fl = boot_frame_encode(cmd, pl, n, frame, sizeof frame);
    if (fl == 0 || t->write(t, frame, fl) != 0) {
        return LINK_IO;
    }
    boot_dec_init(d);
    uint64_t deadline = t->now_ms(t) + (uint64_t)(timeout_ms > 0 ? timeout_ms : 0);
    bool first = true;
    for (;;) {
        if (digmo_interrupted) {
            return LINK_INTR;
        }
        uint64_t now = t->now_ms(t);
        if (now >= deadline && !first) {
            return LINK_TIMEOUT;
        }
        first = false;
        int wait = now >= deadline ? 0 : (int)(deadline - now);
        uint8_t buf[256];
        long got = t->read(t, buf, sizeof buf, wait);
        if (got < 0) {
            return LINK_IO;
        }
        for (long i = 0; i < got; i++) {
            if (boot_dec_byte(d, buf[i]) == 1 && d->cmd == cmd && d->len >= 1) {
                return LINK_OK; /* bytes after the frame are dropped: one request in flight */
            }
        }
    }
}

static int simple(transport_t *t, uint8_t cmd, const uint8_t *pl, uint16_t n, int timeout_ms,
                  uint8_t *status)
{
    static boot_dec_t d;
    int st = exchange(t, &d, cmd, pl, n, timeout_ms);
    if (st == LINK_OK) {
        *status = d.buf[0];
    }
    return st;
}

int boot_hello(transport_t *t, boot_hello_t *out, int timeout_ms)
{
    static boot_dec_t d;
    int st = exchange(t, &d, BOOT_CMD_HELLO, NULL, 0, timeout_ms);
    if (st != LINK_OK) {
        return st;
    }
    if (d.buf[0] != BOOT_ST_OK || d.len < 12) {
        return LINK_IO;
    }
    memset(out, 0, sizeof *out);
    out->proto = d.buf[1];
    out->app_base = rd32(d.buf + 2);
    out->region = rd32(d.buf + 6);
    out->page = (uint16_t)(d.buf[10] | d.buf[11] << 8);
    size_t vl = d.len - 12u;
    if (vl > sizeof out->version - 1) {
        vl = sizeof out->version - 1;
    }
    memcpy(out->version, d.buf + 12, vl);
    return LINK_OK;
}

int boot_erase(transport_t *t, uint32_t length, int timeout_ms, uint8_t *status)
{
    uint8_t pl[4];
    wr32(pl, length);
    return simple(t, BOOT_CMD_ERASE, pl, sizeof pl, timeout_ms, status);
}

int boot_write(transport_t *t, uint32_t offset, const uint8_t *p, uint32_t n, int timeout_ms,
               uint8_t *status)
{
    uint8_t pl[4 + BOOT_WRITE_MAX];
    if (n > BOOT_WRITE_MAX) {
        return LINK_IO;
    }
    wr32(pl, offset);
    memcpy(pl + 4, p, n);
    return simple(t, BOOT_CMD_WRITE, pl, (uint16_t)(4 + n), timeout_ms, status);
}

int boot_verify(transport_t *t, uint32_t *length, uint32_t *crc, int timeout_ms, uint8_t *status)
{
    static boot_dec_t d;
    int st = exchange(t, &d, BOOT_CMD_VERIFY, NULL, 0, timeout_ms);
    if (st != LINK_OK) {
        return st;
    }
    *status = d.buf[0];
    if (*status == BOOT_ST_OK) {
        if (d.len < 9) {
            return LINK_IO;
        }
        *length = rd32(d.buf + 1);
        *crc = rd32(d.buf + 5);
    }
    return LINK_OK;
}

int boot_run(transport_t *t, int timeout_ms, uint8_t *status)
{
    return simple(t, BOOT_CMD_RUN, NULL, 0, timeout_ms, status);
}
