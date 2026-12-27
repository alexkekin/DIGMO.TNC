/*
 * WeAct STM32G431 CoreBoard user button KEY on PC13 (active high, internal pull-down,
 * matching firmware/bootloader/main.c). Initialised outside CubeMX gpio.c so regeneration
 * does not disturb it.
 */
#ifndef BOARD_KEY_H
#define BOARD_KEY_H

#include <stdbool.h>

void board_key_init(void);
bool board_key_pressed(void);

#endif /* BOARD_KEY_H */
