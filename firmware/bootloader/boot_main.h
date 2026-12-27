/* Bootloader-wide declarations. */
#ifndef BOOT_MAIN_H
#define BOOT_MAIN_H

#include <stdbool.h>

/* Set by NMI_Handler when a flash read hit an uncorrectable ECC error (a write or erase cut by a
 * power loss); the read returned garbage instead of hanging in the NMI. */
extern volatile bool boot_ecc_error;

void Error_Handler(void) __attribute__((noreturn));

#endif
