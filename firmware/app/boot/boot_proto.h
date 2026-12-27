/*
 * Bootloader wire protocol (HAL-free; shared by the bootloader and digmo).
 * Frame: 'D' 'B' | cmd u8 | len u16 LE | payload[len] | CRC-16/X-25 of cmd..payload (LE).
 * Requests: HELLO none; ERASE length u32; WRITE offset u32 + data; VERIFY none; RUN none.
 * Replies: same cmd, payload = status u8 then HELLO proto u8, app_base u32, region u32, page u16,
 * version ascii; VERIFY length u32, crc u32 (only with BOOT_ST_OK).
 */
#ifndef BOOT_PROTO_H
#define BOOT_PROTO_H

#include <stddef.h>
#include <stdint.h>

#define BOOT_MAX_PAYLOAD  1040
#define BOOT_PROTO_VERSION 1u
#define BOOT_WRITE_MAX    1024u /* data bytes per WRITE, multiple of 8 */

enum { BOOT_CMD_HELLO = 1, BOOT_CMD_ERASE = 2, BOOT_CMD_WRITE = 3, BOOT_CMD_VERIFY = 4, BOOT_CMD_RUN = 5 };
enum { BOOT_ST_OK = 0, BOOT_ST_FRAME = 1, BOOT_ST_RANGE = 2, BOOT_ST_FLASH = 3, BOOT_ST_INVALID = 4, BOOT_ST_UNKNOWN = 5 };

/* Encodes a frame; returns its length, or 0 if it does not fit in cap or len > BOOT_MAX_PAYLOAD. */
size_t boot_frame_encode(uint8_t cmd, const uint8_t *payload, uint16_t len, uint8_t *out, size_t cap);

typedef struct {
    uint8_t state;
    uint8_t cmd;
    uint16_t len, got;
    uint8_t buf[BOOT_MAX_PAYLOAD + 2]; /* payload, then the two CRC bytes while receiving */
    uint32_t bad;
} boot_dec_t;

void boot_dec_init(boot_dec_t *d);
/* 1 = complete frame in d->cmd/d->buf/d->len; 0 = more; -1 = bad CRC or oversize (counted, resync). */
int boot_dec_byte(boot_dec_t *d, uint8_t b);

#endif
