#include "kiss_reply.h"

void kiss_reply_init(kiss_reply_t *r)
{
    r->len = 0;
    r->dropped = 0;
}

bool kiss_reply_add(kiss_reply_t *r, uint8_t port, const uint8_t *data, size_t len)
{
    size_t n = kiss_encode_cmd((uint8_t)((port << 4) | KISS_CMD_SETHW), data, len,
                               &r->buf[r->len], KISS_REPLY_MAX - r->len);
    if (n == 0u) {
        r->dropped++;
        return false;
    }
    r->len += n;
    return true;
}

void kiss_reply_clear(kiss_reply_t *r)
{
    r->len = 0;
}
