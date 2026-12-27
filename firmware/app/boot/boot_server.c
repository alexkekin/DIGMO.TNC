#include "boot_server.h"

#include <string.h>

#define VERSION_STR "1.0.0"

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

static uint8_t do_erase(boot_server_t *s, const uint8_t *pl, uint16_t len)
{
    if (len != 4) {
        return BOOT_ST_FRAME;
    }
    uint32_t length = rd32(pl);
    if (length == 0 || length > APP_REGION_SIZE) {
        return BOOT_ST_RANGE;
    }
    uint32_t pages = (length + BOOT_PAGE_SIZE - 1u) / BOOT_PAGE_SIZE;
    for (uint32_t i = 0; i < pages; i++) { /* page 0 first: invalidates the image at once */
        if (!s->ops.erase_page(s->ops.ctx, i)) {
            return BOOT_ST_FLASH;
        }
    }
    return BOOT_ST_OK;
}

static uint8_t do_write(boot_server_t *s, const uint8_t *pl, uint16_t len)
{
    if (len < 4) {
        return BOOT_ST_FRAME;
    }
    uint32_t off = rd32(pl);
    uint32_t n = (uint32_t)len - 4u;
    if (n == 0 || n > BOOT_WRITE_MAX || (n & 7u) != 0 || (off & 7u) != 0 || off > APP_REGION_SIZE - n) {
        return BOOT_ST_RANGE;
    }
    if (!s->ops.program(s->ops.ctx, off, pl + 4, n)) {
        return BOOT_ST_FLASH;
    }
    return memcmp(s->ops.region + off, pl + 4, n) == 0 ? BOOT_ST_OK : BOOT_ST_FLASH;
}

size_t boot_server_handle(boot_server_t *s, uint8_t cmd, const uint8_t *payload, uint16_t len,
                          uint8_t *reply, size_t cap)
{
    uint8_t out[24];
    uint16_t n = 1;
    uint8_t st = BOOT_ST_OK;

    switch (cmd) {
    case BOOT_CMD_HELLO:
        if (len != 0) {
            st = BOOT_ST_FRAME;
            break;
        }
        out[n++] = BOOT_PROTO_VERSION;
        wr32(out + n, APP_BASE);
        n += 4;
        wr32(out + n, APP_REGION_SIZE);
        n += 4;
        out[n++] = (uint8_t)BOOT_PAGE_SIZE;
        out[n++] = (uint8_t)(BOOT_PAGE_SIZE >> 8);
        memcpy(out + n, VERSION_STR, sizeof VERSION_STR - 1);
        n += sizeof VERSION_STR - 1;
        break;
    case BOOT_CMD_ERASE:
        st = do_erase(s, payload, len);
        break;
    case BOOT_CMD_WRITE:
        st = do_write(s, payload, len);
        break;
    case BOOT_CMD_VERIFY:
    case BOOT_CMD_RUN:
        if (len != 0) {
            st = BOOT_ST_FRAME;
        } else if (app_image_check(s->ops.region, APP_REGION_SIZE, APP_BASE) != APP_OK) {
            st = BOOT_ST_INVALID;
        } else if (cmd == BOOT_CMD_RUN) {
            s->run_requested = true;
        } else {
            const uint8_t *d = s->ops.region + APP_DESC_OFFSET;
            wr32(out + n, rd32(d + 4)); /* length */
            wr32(out + n + 4, rd32(d + 8)); /* crc */
            n += 8;
        }
        break;
    default:
        st = BOOT_ST_UNKNOWN;
        break;
    }
    out[0] = st;
    if (st != BOOT_ST_OK) {
        n = 1;
    }
    return boot_frame_encode(cmd, out, n, reply, cap);
}
