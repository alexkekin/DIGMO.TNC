/* The WeAct module's own LED on PA8 (LED_BOARD, active high): heartbeat or safe mode. */
#ifndef BOARD_LED_H
#define BOARD_LED_H

#include <stdbool.h>

/* Call after MX_GPIO_Init(). */
void board_led_set(bool on);

#endif /* BOARD_LED_H */
