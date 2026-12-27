#include "digi_jumper.h"

#include "main.h"

bool digi_jumper_read(void)
{
    /* DIGI_MODE (PB11): input with pull-up, JP2 pulls it to GND */
    return HAL_GPIO_ReadPin(DIGI_MODE_GPIO_Port, DIGI_MODE_Pin) == GPIO_PIN_RESET;
}
