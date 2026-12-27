/*
 * Status LED logic (no HAL): TX follows PTT, DCD is lit while a carrier/frame is being
 * received, RX blinks after a valid frame, ERROR after a bad one.
 *
 * Hardware access goes through ind_port_t, so the module builds and is tested on a PC.
 * Call ind_ptt/ind_dcd/ind_frame from task context (not from ISRs); call ind_tick
 * periodically (every 10 ms is enough) to switch timed LEDs off.
 */
#ifndef INDICATOR_H
#define INDICATOR_H

#include <stdbool.h>
#include <stdint.h>

#define IND_RX_OK_MS    200u  /* RX on time after a valid frame */
#define IND_RX_ERROR_MS 500u  /* ERROR on time after a bad frame */

typedef enum {
    IND_LED_TX,
    IND_LED_DCD,
    IND_LED_RX,
    IND_LED_ERROR,
    IND_LED_COUNT
} ind_led_t;

typedef struct {
    void (*write)(ind_led_t led, bool on); /* drive one LED */
    uint32_t (*now_ms)(void);              /* monotonic millisecond clock */
    void (*lock)(void);                    /* optional (may be NULL): guards state against */
    void (*unlock)(void);                  /*   concurrent callers from different tasks */
} ind_port_t;

/* Store the port (must outlive the module) and switch all LEDs off. */
void ind_init(const ind_port_t *port);

/* TX LED follows the PTT state; call together with switching PTT. */
void ind_ptt(bool on);

/* DCD LED: on while the demodulator detects a carrier / frame in progress. */
void ind_dcd(bool active);

/* End of a received frame: valid -> RX for IND_RX_OK_MS, else ERROR for IND_RX_ERROR_MS.
 * A new event while the LED is still lit restarts its timer. */
void ind_frame(bool valid);

/* Switch off timed LEDs whose time has elapsed. */
void ind_tick(void);

/* Current logical LED state (for tests and diagnostics). */
bool ind_is_on(ind_led_t led);

/* Override mode for RX level setup: while on, normal LED writes are suppressed (logical TX/DCD
 * state is still tracked) and ind_override_leds() drives DCD/RX/ERROR directly with TX off.
 * Turning override off clears RX/ERROR and restores hardware TX and DCD to their logical state. */
void ind_override(bool on);
void ind_override_leds(bool dcd, bool rx, bool err);

#endif /* INDICATOR_H */
