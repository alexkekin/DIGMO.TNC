#include "board_led.h"

#include "main.h"

void board_led_set(bool on)
{
    /* PA8 -> LED -> GND on the module: high = on */
    HAL_GPIO_WritePin(LED_BOARD_GPIO_Port, LED_BOARD_Pin, on ? GPIO_PIN_SET : GPIO_PIN_RESET);
}
