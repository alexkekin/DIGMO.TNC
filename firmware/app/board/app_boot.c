#include "app_boot.h"

#include "boot_handoff.h"
#include "main.h"

/* Zero-filled here; cmake/app_desc.c computes length and CRC from the .bin after the build and
 * objcopy writes them back into this section. The linker script puts it at APP_BASE + 0x200. */
const app_desc_t app_desc __attribute__((section(".app_desc"), used));

/* The record sits below the application RAM (0x20000010..), so no variable overlaps it. volatile keeps
 * the stores from being dropped or moved past the reset. */
static volatile boot_handoff_t *handoff(void)
{
    return (volatile boot_handoff_t *)BOOT_HANDOFF_ADDR;
}

void app_boot_enter_bootloader(void)
{
    boot_handoff_request_stay((boot_handoff_t *)handoff());
    __DSB();
    NVIC_SystemReset();
}

void app_boot_clear_attempts(void)
{
    boot_handoff_clear_attempts((boot_handoff_t *)handoff());
    __DSB();
}

