#include "boot_proto.h"

#include "crc16.h"

enum { S_SYNC1, S_SYNC2, S_CMD, S_LEN0, S_LEN1, S_BODY };

size_t boot_frame_encode(uint8_t cmd, const uint8_t *payload, uint16_t len, uint8_t *out, size_t cap)
{
    if (len > BOOT_MAX_PAYLOAD || cap < (size_t)len + 7u) {
        return 0;
    }
    out[0] = 0x44;
    out[1] = 0x42;
    out[2] = cmd;
    out[3] = (uint8_t)len;
    out[4] = (uint8_t)(len >> 8);
    for (uint16_t i = 0; i < len; i++) {
        out[5 + i] = payload[i];
    }
    uint16_t crc = crc16_fcs(out + 2, (size_t)len + 3u);
    out[5 + len] = (uint8_t)crc;
    out[6 + len] = (uint8_t)(crc >> 8);
    return (size_t)len + 7u;
}

void boot_dec_init(boot_dec_t *d)
{
    d->state = S_SYNC1;
    d->cmd = 0;
    d->len = 0;
    d->got = 0;
    d->bad = 0;
}

static int fail(boot_dec_t *d)
{
    d->bad++;
    d->state = S_SYNC1;
    return -1;
}

int boot_dec_byte(boot_dec_t *d, uint8_t b)
{
    switch (d->state) {
    case S_SYNC1:
        if (b == 0x44) {
            d->state = S_SYNC2;
        }
        break;
    case S_SYNC2:
        if (b == 0x42) {
            d->state = S_CMD;
        } else if (b != 0x44) {
            d->state = S_SYNC1;
        }
        break;
    case S_CMD:
        d->cmd = b;
        d->state = S_LEN0;
        break;
    case S_LEN0:
        d->len = b;
        d->state = S_LEN1;
        break;
    case S_LEN1:
        d->len = (uint16_t)(d->len | (uint16_t)b << 8);
        if (d->len > BOOT_MAX_PAYLOAD) {
            return fail(d);
        }
        d->got = 0;
        d->state = S_BODY;
        break;
    default: /* S_BODY */
        d->buf[d->got++] = b;
        if (d->got == (uint16_t)(d->len + 2u)) {
            uint8_t hdr[3] = {d->cmd, (uint8_t)d->len, (uint8_t)(d->len >> 8)};
            uint16_t crc = crc16_update(CRC16_INIT, hdr, 3);
            crc = (uint16_t)(~crc16_update(crc, d->buf, d->len));
            uint16_t rx = (uint16_t)(d->buf[d->len] | (uint16_t)d->buf[d->len + 1u] << 8);
            d->state = S_SYNC1;
            if (crc != rx) {
                d->bad++;
                return -1;
            }
            return 1;
        }
        break;
    }
    return 0;
}
