/*
 * Reply batch to the host (HAL-free): SetHardware replies encoded as KISS frames with command
 * byte (port << 4) | 6, appended back to back. A frame that does not fit is dropped whole and
 * counted; the batch fits the io task's in-flight buffer and goes out in one USB write.
 */
#ifndef KISS_REPLY_H
#define KISS_REPLY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "kiss.h"

#define KISS_REPLY_MAX KISS_ENC_MAX /* 679 */

typedef struct {
    uint8_t buf[KISS_REPLY_MAX];
    size_t len;
    uint32_t dropped; /* frames that did not fit */
} kiss_reply_t;

void kiss_reply_init(kiss_reply_t *r);

/* Append one frame on `port`; false (dropped++) if it does not fit. */
bool kiss_reply_add(kiss_reply_t *r, uint8_t port, const uint8_t *data, size_t len);

/* Empty the batch after it was handed to USB (dropped is kept). */
void kiss_reply_clear(kiss_reply_t *r);

#endif /* KISS_REPLY_H */
