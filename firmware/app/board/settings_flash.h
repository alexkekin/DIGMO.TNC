/*
 * Settings in flash (HAL): the settings log (app/kiss/settings_log) over the last two 2 KB pages,
 * 62 and 63 (0x0801F000-0x0801FFFF), which the image must not reach (cmake/check_size.cmake).
 * A double ECC error while reading a torn record raises an NMI; the NMI handler defined here
 * clears it when the address lies in the settings pages, and the read reports the slot as bad.
 * An ECC error anywhere else, or any other NMI, stops the CPU until the IWDG resets it.
 */
#ifndef SETTINGS_FLASH_H
#define SETTINGS_FLASH_H

#include <stdbool.h>

#include "tnc_settings.h"

#define SETTINGS_FLASH_ADDR       0x0801F000u
#define SETTINGS_FLASH_FIRST_PAGE 62u

/* Boot, before the scheduler: newest valid record into out; false (out = defaults) if none. */
bool settings_flash_load(tnc_settings_t *out);

/* Modem task, idle only (an erase stalls the CPU for ~20 ms): append s; false on failure. */
bool settings_flash_save(const tnc_settings_t *s);

#endif /* SETTINGS_FLASH_H */
