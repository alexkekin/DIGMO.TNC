#include "boot_handoff.h"

static bool valid(const boot_handoff_t *h)
{
    return h->magic == BOOT_HANDOFF_MAGIC && h->magic_inv == ~BOOT_HANDOFF_MAGIC;
}

void boot_handoff_sanitize(boot_handoff_t *h)
{
    if (!valid(h)) {
        h->magic = BOOT_HANDOFF_MAGIC;
        h->flags = 0;
        h->attempts = 0;
        h->magic_inv = ~BOOT_HANDOFF_MAGIC;
    }
}

void boot_handoff_request_stay(boot_handoff_t *h)
{
    boot_handoff_sanitize(h);
    h->flags |= BOOT_FLAG_STAY;
}

void boot_handoff_clear_attempts(boot_handoff_t *h)
{
    boot_handoff_sanitize(h);
    h->attempts = 0;
}

boot_reason_t boot_decide(boot_handoff_t *h, bool key_pressed, bool image_ok)
{
    boot_handoff_sanitize(h);
    if (h->flags & BOOT_FLAG_STAY) {
        h->flags &= ~BOOT_FLAG_STAY;
        return BOOT_STAY_FLAG;
    }
    if (key_pressed) {
        return BOOT_STAY_KEY;
    }
    if (h->attempts >= BOOT_CRASH_LIMIT) {
        return BOOT_STAY_CRASH;
    }
    if (!image_ok) {
        return BOOT_STAY_NO_IMAGE;
    }
    h->attempts++;
    return BOOT_RUN;
}

bool boot_should_retry(boot_reason_t r, bool usb_configured_ever, uint32_t elapsed_ms)
{
    return r == BOOT_STAY_CRASH && !usb_configured_ever && elapsed_ms >= BOOT_RETRY_MS;
}
