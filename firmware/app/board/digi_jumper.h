/* Digipeater-mode jumper (PB11 to GND = closed). Read once at start by the io task. */
#ifndef DIGI_JUMPER_H
#define DIGI_JUMPER_H

#include <stdbool.h>

/* True if the jumper is closed (pin low). Call after MX_GPIO_Init(). */
bool digi_jumper_read(void);

#endif /* DIGI_JUMPER_H */
