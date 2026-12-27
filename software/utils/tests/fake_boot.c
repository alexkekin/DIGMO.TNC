#include "fake_boot.h"

#include <string.h>

#include "boot_proto.h"
#include "boot_server.h"
#include "interrupt.h"

#define OUT_MAX 4096u

static struct {
    transport_t t; /* first member */
    uint64_t now;
    uint8_t *region;
    boot_server_t srv;
    boot_dec_t dec;
    uint8_t out[OUT_MAX];
    size_t out_len, out_off;
    int drop_after;
    bool muted, fail_program;
    int32_t corrupt_at;
    fake_boot_stats_t st;
} g;

static bool op_erase(void *ctx, uint32_t page)
{
    (void)ctx;
    if (page >= APP_REGION_SIZE / BOOT_PAGE_SIZE) {
        return false;
    }
    memset(g.region + page * BOOT_PAGE_SIZE, 0xFF, BOOT_PAGE_SIZE);
    return true;
}

static bool op_program(void *ctx, uint32_t off, const uint8_t *p, uint32_t n)
{
    (void)ctx;
    if (g.fail_program || off + n > APP_REGION_SIZE) {
        return false;
    }
    memcpy(g.region + off, p, n);
    return true;
}

static void handle(void)
{
    uint8_t cmd = g.dec.cmd;
    if (cmd == BOOT_CMD_WRITE) {
        if (g.drop_after >= 0 && g.st.writes >= g.drop_after) {
            g.muted = true;
        }
        if (g.muted) {
            return;
        }
        if (g.st.writes < FAKE_BOOT_ORDER_MAX && g.dec.len >= 4) {
            g.st.order[g.st.writes] = (uint32_t)g.dec.buf[0] | (uint32_t)g.dec.buf[1] << 8 |
                                      (uint32_t)g.dec.buf[2] << 16 | (uint32_t)g.dec.buf[3] << 24;
        }
        g.st.writes++;
    }
    if (g.muted) {
        return;
    }
    if (cmd == BOOT_CMD_ERASE) {
        g.st.erases++;
    }
    size_t n = boot_server_handle(&g.srv, cmd, g.dec.buf, g.dec.len, g.out + g.out_len,
                                  OUT_MAX - g.out_len);
    g.out_len += n;
    if (cmd == BOOT_CMD_WRITE && g.corrupt_at >= 0 && g.dec.len >= 4) {
        uint32_t off = (uint32_t)g.dec.buf[0] | (uint32_t)g.dec.buf[1] << 8 |
                       (uint32_t)g.dec.buf[2] << 16 | (uint32_t)g.dec.buf[3] << 24;
        uint32_t c = (uint32_t)g.corrupt_at;
        if (c >= off && c < off + g.dec.len - 4u) {
            g.region[c] ^= 0xFF;
        }
    }
    if (cmd == BOOT_CMD_RUN && g.srv.run_requested) {
        g.st.runs++;
        g.srv.run_requested = false;
    }
}

static int fb_write(transport_t *t, const uint8_t *buf, size_t n)
{
    (void)t;
    for (size_t i = 0; i < n; i++) {
        if (boot_dec_byte(&g.dec, buf[i]) == 1) {
            handle();
        }
    }
    return 0;
}

static long fb_read(transport_t *t, uint8_t *buf, size_t max, int timeout_ms)
{
    (void)t;
    size_t avail = g.out_len - g.out_off;
    if (avail == 0) {
        g.out_len = g.out_off = 0;
        g.now += (uint64_t)(timeout_ms > 0 ? timeout_ms : 0);
        return 0;
    }
    size_t m = avail < max ? avail : max;
    memcpy(buf, g.out + g.out_off, m);
    g.out_off += m;
    return (long)m;
}

static uint64_t fb_now(transport_t *t)
{
    (void)t;
    return g.now;
}

static void fb_close(transport_t *t)
{
    (void)t;
}

transport_t *fake_boot_open(uint8_t *region)
{
    memset(&g, 0, sizeof g);
    memset(region, 0xFF, APP_REGION_SIZE);
    g.t = (transport_t){fb_write, fb_read, fb_now, fb_close};
    g.region = region;
    g.srv.ops = (boot_flash_ops_t){op_erase, op_program, region, NULL};
    g.drop_after = -1;
    g.corrupt_at = -1;
    boot_dec_init(&g.dec);
    digmo_interrupted = 0;
    return &g.t;
}

const fake_boot_stats_t *fake_boot_stats(void)
{
    return &g.st;
}

void fake_boot_drop_after_writes(int n)
{
    g.drop_after = n;
}

void fake_boot_fail_program(bool on)
{
    g.fail_program = on;
}

void fake_boot_corrupt_at(int32_t offset)
{
    g.corrupt_at = offset;
}
