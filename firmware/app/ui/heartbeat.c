#include "heartbeat.h"

bool heartbeat_led_mode(uint32_t now_ms, heartbeat_mode_t mode)
{
    switch (mode) {
    case HEARTBEAT_SAFE:
        return true;
    case HEARTBEAT_METER:
        return (now_ms % HEARTBEAT_METER_PERIOD_MS) < HEARTBEAT_METER_ON_MS;
    case HEARTBEAT_NORMAL:
    default:
        return (now_ms % HEARTBEAT_PERIOD_MS) < HEARTBEAT_ON_MS;
    }
}

bool heartbeat_led(uint32_t now_ms, bool safe_mode)
{
    return heartbeat_led_mode(now_ms, safe_mode ? HEARTBEAT_SAFE : HEARTBEAT_NORMAL);
}
