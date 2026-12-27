/*
 * Board side of the reset record (app/diag): the record in RAM that survives a reset (.noinit,
 * guarded after build by cmake/check_noinit.cmake), the reset cause from RCC_CSR, boot-stage
 * marks, the fault handlers (HardFault, MemManage, BusFault, UsageFault) and the safe-mode clock
 * setup (HSI 16 MHz, no HSE, no PLL).
 */
#ifndef DIAG_BOARD_H
#define DIAG_BOARD_H

#include <stdbool.h>
#include <stdint.h>

#include "diag.h"

/* First thing in main(), before HAL_Init: read the reset cause from RCC_CSR, clear the flags
 * (RMVF), update the record. Returns true = safe mode for this boot (cached). */
bool diag_board_boot(void);

/* The decision of diag_board_boot (false before it runs). */
bool diag_safe_mode(void);

const diag_store_t *diag_board_store(void);

/* Mark boot stages reached (DIAG_STAGE_* bits). Task or main context. */
void diag_board_stage(uint16_t bits);

/* Running long enough (DIAG_STABLE_MS): clears the failed-boot count. Task context. */
void diag_board_stable(void);

/* Error_Handler: caller = its return address. */
void diag_board_error(uint32_t caller);

/* Stack overflow hook: task name (first 4 characters packed little-endian into addr). */
void diag_board_stack_overflow(const char *task);

/* NMI that is not an ECC error in the settings pages: FLASH_ECCR is kept in the address field. */
void diag_board_nmi(uint32_t eccr);

/* Idle hook: the watchdog check-ins seen so far (wd_peek()). */
void diag_board_note_wd(unsigned mask);

/* Load probe: modem task per processed block (block counter, DWT cycles of the block); io task
 * per tick (HAL_GetTick). Each writes only its own word-sized fields: no lock needed. */
void diag_board_note_load(uint32_t blocks, uint32_t cycles);
void diag_board_note_uptime(uint32_t ms);

/* Safe-mode clocks: SYSCLK = HSI 16 MHz, AHB/APB /1, HSI48 (USB) and LSI (IWDG) on, flash
 * latency 0. Instead of SystemClock_Config(); Error_Handler on failure. */
void safe_clock_config(void);

#endif /* DIAG_BOARD_H */
