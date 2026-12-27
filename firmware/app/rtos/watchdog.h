/*
 * Watchdog check-in (no HAL, no RTOS): every client task calls wd_checkin() on each loop pass;
 * the idle hook refreshes the IWDG only when wd_take_all() reports that every client checked
 * in since the last refresh. A stuck task, or a task hogging the CPU so the idle task never
 * runs, therefore ends in a watchdog reset.
 *
 * Lock-free (C11 atomics): safe to call wd_checkin from any task while the idle hook runs
 * wd_take_all. The atomics are ISR-safe, but the module is meant for task context.
 */
#ifndef WATCHDOG_H
#define WATCHDOG_H

#include <stdbool.h>

typedef enum {
    WD_MODEM = 0,
    WD_IO = 1,
    WD_CLIENT_COUNT
} wd_client_t;

#define WD_ALL_MASK ((1u << WD_CLIENT_COUNT) - 1u)

/* Clear all check-ins and set which clients must check in (bit mask of 1u << wd_client_t). */
void wd_init(unsigned required_mask);

/* Mark client c as alive. */
void wd_checkin(wd_client_t c);

/* True iff every required client checked in since the last true result; a true result clears
 * all check-ins, a false one clears nothing. */
bool wd_take_all(void);

/* Current check-in bits, not cleared. */
unsigned wd_peek(void);

#endif /* WATCHDOG_H */
