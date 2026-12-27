/* Status LEDs on the carrier board (top to bottom: TX PB9, DCD PB7, RX PB6, ERROR PB5). */
#ifndef LED_H
#define LED_H

/* Bind app/ui/indicator to the LED GPIOs; all LEDs off. Call after MX_GPIO_Init(),
 * before the scheduler starts. Then use ind_dcd()/ind_frame() and call ind_tick() periodically. */
void led_init(void);

#endif /* LED_H */
