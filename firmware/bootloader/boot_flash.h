/* Flash access for boot_server: application region only (pages 8..61). */
#ifndef BOOT_FLASH_H
#define BOOT_FLASH_H

#include "boot_server.h"

#define BOOT_FLASH_FIRST_PAGE 8u  /* APP_BASE / 2 KB */
#define BOOT_FLASH_END_PAGE   62u /* settings pages 62/63 are never touched */

extern const boot_flash_ops_t boot_flash_ops;

#endif
