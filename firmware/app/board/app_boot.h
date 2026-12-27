/* Application image descriptor and bootloader entry (the descriptor is filled after linking). */
#ifndef APP_BOOT_H
#define APP_BOOT_H

#include "app_image.h"

/* Enter the USB bootloader (implemented with the boot hand-off). */
void app_boot_enter_bootloader(void);
/* Tell the bootloader this start worked (implemented with the boot hand-off). */
void app_boot_clear_attempts(void);

extern const app_desc_t app_desc;

#endif
