/*
 * Debounced long-press button state machine (HAL-free).
 *
 * Sampled periodically (e.g. every 10 ms) with the raw pressed state and a monotonic millisecond
 * clock. Debounces edges over BUTTON_DEBOUNCE_MS, ignores a button already held at startup until
 * released, and returns true once when held continuously for at least BUTTON_LONG_MS.
 */
#ifndef BUTTON_H
#define BUTTON_H

#include <stdbool.h>
#include <stdint.h>

#define BUTTON_DEBOUNCE_MS 50u
#define BUTTON_LONG_MS     2000u

typedef struct {
    bool stable;       /* debounced state */
    bool raw;          /* last observed raw state */
    bool raw_valid;    /* raw_since initialized */
    bool fired;        /* long-press already fired for this hold */
    bool wait_release; /* pressed at startup: ignore until released */
    uint32_t raw_since;
    uint32_t press_at;
} button_t;

void button_init(button_t *b, bool pressed_now);

/* Returns true once per continuous hold >= BUTTON_LONG_MS (while still held). */
bool button_poll(button_t *b, bool pressed, uint32_t now_ms);

#endif /* BUTTON_H */
