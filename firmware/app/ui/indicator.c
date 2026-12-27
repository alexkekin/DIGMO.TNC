#include "indicator.h"

#include <stddef.h>

typedef struct {
    bool on;
    bool timed;       /* switched off by ind_tick when off_at is reached */
    uint32_t off_at;
} ind_state_t;

static const ind_port_t *s_port;
static ind_state_t s_led[IND_LED_COUNT];
static bool s_override;

static void lock(void)
{
    if (s_port->lock != NULL) {
        s_port->lock();
    }
}

static void unlock(void)
{
    if (s_port->unlock != NULL) {
        s_port->unlock();
    }
}

/* Caller holds the lock. */
static void set_led(ind_led_t led, bool on)
{
    s_led[led].on = on;
    s_port->write(led, on);
}

static void set_steady(ind_led_t led, bool on)
{
    lock();
    s_led[led].timed = false;
    s_led[led].on = on;
    if (!s_override) {
        s_port->write(led, on);
    }
    unlock();
}

void ind_init(const ind_port_t *port)
{
    s_port = port;
    s_override = false;
    for (int i = 0; i < IND_LED_COUNT; i++) {
        s_led[i].timed = false;
        s_led[i].off_at = 0;
        set_led((ind_led_t)i, false);
    }
}

void ind_ptt(bool on)
{
    set_steady(IND_LED_TX, on);
}

void ind_dcd(bool active)
{
    set_steady(IND_LED_DCD, active);
}

void ind_frame(bool valid)
{
    const ind_led_t led = valid ? IND_LED_RX : IND_LED_ERROR;
    const uint32_t duration = valid ? IND_RX_OK_MS : IND_RX_ERROR_MS;

    lock();
    if (!s_override) {
        s_led[led].off_at = s_port->now_ms() + duration;
        s_led[led].timed = true;
        set_led(led, true);
    }
    unlock();
}

void ind_tick(void)
{
    lock();
    if (!s_override) {
        const uint32_t now = s_port->now_ms();
        for (int i = 0; i < IND_LED_COUNT; i++) {
            /* wrap-safe "now >= off_at" */
            if (s_led[i].timed && (int32_t)(now - s_led[i].off_at) >= 0) {
                s_led[i].timed = false;
                set_led((ind_led_t)i, false);
            }
        }
    }
    unlock();
}

bool ind_is_on(ind_led_t led)
{
    return s_led[led].on;
}

void ind_override(bool on)
{
    lock();
    if (on) {
        s_override = true;
        s_led[IND_LED_RX].timed = false;
        s_led[IND_LED_RX].on = false;
        s_led[IND_LED_ERROR].timed = false;
        s_led[IND_LED_ERROR].on = false;
        for (int i = 0; i < IND_LED_COUNT; i++) {
            s_port->write((ind_led_t)i, false);
        }
    } else if (s_override) {
        s_override = false;
        s_led[IND_LED_RX].timed = false;
        s_led[IND_LED_RX].on = false;
        s_led[IND_LED_ERROR].timed = false;
        s_led[IND_LED_ERROR].on = false;
        for (int i = 0; i < IND_LED_COUNT; i++) {
            s_port->write((ind_led_t)i, s_led[i].on);
        }
    }
    unlock();
}

void ind_override_leds(bool dcd, bool rx, bool err)
{
    lock();
    if (s_override) {
        s_port->write(IND_LED_TX, false);
        s_port->write(IND_LED_DCD, dcd);
        s_port->write(IND_LED_RX, rx);
        s_port->write(IND_LED_ERROR, err);
    }
    unlock();
}
