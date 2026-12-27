/* Interrupt and exception handlers of the bootloader (the startup file's defaults are weak
 * infinite loops). No IWDG runs here, so a fault resets instead of hanging. */
#include "stm32g4xx_hal.h"

#include "boot_main.h"

extern PCD_HandleTypeDef hpcd_USB_FS;

volatile bool boot_ecc_error;

/* G4 raises an NMI for a double ECC error on a flash read. A torn doubleword of the application
 * region must make the image invalid, not freeze the bootloader (no IWDG, and the same read
 * would happen again after every power-up). */
void NMI_Handler(void)
{
    uint32_t eccr = FLASH->ECCR;
    if ((eccr & FLASH_ECCR_ECCD) != 0u) {
        FLASH->ECCR = eccr | FLASH_ECCR_ECCD; /* write 1 to clear */
        boot_ecc_error = true;
        return;
    }
    NVIC_SystemReset();
}

void HardFault_Handler(void)
{
    NVIC_SystemReset();
}

void SysTick_Handler(void)
{
    HAL_IncTick();
}

void USB_LP_IRQHandler(void)
{
    HAL_PCD_IRQHandler(&hpcd_USB_FS);
}
