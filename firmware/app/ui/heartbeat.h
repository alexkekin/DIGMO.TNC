/*
 * Module LED heartbeat pattern (no HAL): 100 ms on every second in normal mode,
 * constantly on in safe mode, 50 ms on at 5 Hz (200 ms period) in RX level meter mode.
 */
#ifndef HEARTBEAT_H
#define HEARTBEAT_H

#include <stdbool.h>
#include <stdint.h>

#define HEARTBEAT_PERIOD_MS       1000u
#define HEARTBEAT_ON_MS           100u
#define HEARTBEAT_METER_PERIOD_MS 200u /* 5 Hz */
#define HEARTBEAT_METER_ON_MS     50u

typedef enum {
    HEARTBEAT_NORMAL = 0,
    HEARTBEAT_SAFE,
    HEARTBEAT_METER
} heartbeat_mode_t;

/* LED state for the millisecond clock now_ms (wrap at 2^32 is harmless). */
bool heartbeat_led_mode(uint32_t now_ms, heartbeat_mode_t mode);

/* Convenience wrapper for normal vs safe mode. */
bool heartbeat_led(uint32_t now_ms, bool safe_mode);

#endif /* HEARTBEAT_H */
