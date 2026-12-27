/* RAM handoff between application and bootloader, and the boot decision (HAL-free). */
#ifndef BOOT_HANDOFF_H
#define BOOT_HANDOFF_H

#include <stdbool.h>
#include <stdint.h>

#define BOOT_HANDOFF_ADDR  0x20000000u
#define BOOT_CRASH_LIMIT   5u
#define BOOT_RETRY_MS      30000u
#define BOOT_HANDOFF_MAGIC 0x544F4F42u /* "BOOT" */
#define BOOT_FLAG_STAY     1u

typedef struct {
    uint32_t magic;
    uint32_t flags;
    uint32_t attempts; /* application starts since the last clear */
    uint32_t magic_inv;
} boot_handoff_t; /* 16 B */

typedef enum {
    BOOT_RUN,
    BOOT_STAY_FLAG,
    BOOT_STAY_KEY,
    BOOT_STAY_CRASH,
    BOOT_STAY_NO_IMAGE
} boot_reason_t;

/* Invalid magic -> zeroed valid record. */
void boot_handoff_sanitize(boot_handoff_t *h);
/* App, before NVIC_SystemReset. */
void boot_handoff_request_stay(boot_handoff_t *h);
/* App, after 5 s of stable run; also the bootloader retry. */
void boot_handoff_clear_attempts(boot_handoff_t *h);
boot_reason_t boot_decide(boot_handoff_t *h, bool key_pressed, bool image_ok);
bool boot_should_retry(boot_reason_t r, bool usb_configured_ever, uint32_t elapsed_ms);

#endif
