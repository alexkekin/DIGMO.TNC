/*
 * Client side of the bootloader protocol (firmware/app/boot/boot_proto.h) over a transport.
 * Each call sends one request and waits for the reply with the same command; other replies and
 * undecodable bytes are skipped until the timeout. Return LINK_OK whenever a matching reply
 * arrived (the protocol status goes to *status), else LINK_TIMEOUT / LINK_IO / LINK_INTR.
 */
#ifndef DIGMO_BOOT_LINK_H
#define DIGMO_BOOT_LINK_H

#include <stdint.h>

#include "link.h"
#include "transport.h"

typedef struct {
    uint8_t proto;
    uint32_t app_base, region;
    uint16_t page;
    char version[16];
} boot_hello_t;

#define BOOT_LINK_ERASE_TIMEOUT_MS 5000 /* 54 pages x ~25 ms, with margin */

/* LINK_IO also when the reply status is not OK or the payload is malformed. */
int boot_hello(transport_t *t, boot_hello_t *out, int timeout_ms);
int boot_erase(transport_t *t, uint32_t length, int timeout_ms, uint8_t *status);
int boot_write(transport_t *t, uint32_t offset, const uint8_t *p, uint32_t n, int timeout_ms,
               uint8_t *status);
/* *length and *crc are set only when *status == BOOT_ST_OK. */
int boot_verify(transport_t *t, uint32_t *length, uint32_t *crc, int timeout_ms, uint8_t *status);
int boot_run(transport_t *t, int timeout_ms, uint8_t *status);

#endif
