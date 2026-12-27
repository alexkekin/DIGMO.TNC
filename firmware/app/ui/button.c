#include "button.h"

#include <string.h>

void button_init(button_t *b, bool pressed_now)
{
    memset(b, 0, sizeof *b);
    b->stable = pressed_now;
    b->raw = pressed_now;
    b->wait_release = pressed_now;
}

bool button_poll(button_t *b, bool pressed, uint32_t now_ms)
{
    if (!b->raw_valid || pressed != b->raw) {
        b->raw = pressed;
        b->raw_since = now_ms;
        b->raw_valid = true;
    }

    if (b->raw != b->stable && (uint32_t)(now_ms - b->raw_since) >= BUTTON_DEBOUNCE_MS) {
        b->stable = b->raw;
        if (b->stable) {
            b->press_at = b->raw_since;
            b->fired = false;
        } else {
            b->fired = false;
            b->wait_release = false;
        }
    }

    if (b->stable && pressed && !b->wait_release && !b->fired &&
        (uint32_t)(now_ms - b->press_at) >= BUTTON_LONG_MS) {
        b->fired = true;
        return true;
    }
    return false;
}
