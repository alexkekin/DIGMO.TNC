/* Diagnostic ids shared by the firmware and the digmo PC utility: enums and defines only. */
#ifndef DIAG_IDS_H
#define DIAG_IDS_H

#include <stdint.h>

typedef enum {
    DIAG_CAUSE_NONE = 0,
    DIAG_CAUSE_POWER,
    DIAG_CAUSE_PIN,
    DIAG_CAUSE_SOFTWARE,
    DIAG_CAUSE_IWDG,
    DIAG_CAUSE_WWDG,
    DIAG_CAUSE_LOWPOWER,
    DIAG_CAUSE_OPTION
} diag_cause_t;

typedef enum {
    DIAG_FAULT_NONE = 0,
    DIAG_FAULT_ERROR_HANDLER,
    DIAG_FAULT_HARD,
    DIAG_FAULT_MEMMANAGE,
    DIAG_FAULT_BUS,
    DIAG_FAULT_USAGE,
    DIAG_FAULT_STACK,
    DIAG_FAULT_WATCHDOG,
    DIAG_FAULT_NMI /* appended: ids are shared with digmo */
} diag_fault_t;

/* Boot stages reached (bitmask: io and modem reach their stages concurrently). */
#define DIAG_STAGE_CLOCKS      0x001u
#define DIAG_STAGE_PERIPH      0x002u
#define DIAG_STAGE_AUDIO_INIT  0x004u
#define DIAG_STAGE_SCHEDULER   0x008u
#define DIAG_STAGE_USB         0x010u /* io task running, USB initialised */
#define DIAG_STAGE_OPAMP       0x020u
#define DIAG_STAGE_ADC_CAL     0x040u
#define DIAG_STAGE_AUDIO_START 0x080u
#define DIAG_STAGE_FIRST_BLOCK 0x100u
#define DIAG_STAGE_STABLE      0x200u

/* Info word: bits 0-7 cause, 8-15 fault, 16-23 watchdog mask,
 * 24 HFSR.VECTTBL, 25 HFSR.FORCED, 26 HFSR.DEBUGEVT. */
#define DIAG_INFO_CAUSE_SHIFT 0
#define DIAG_INFO_FAULT_SHIFT 8
#define DIAG_INFO_WD_SHIFT    16
#define DIAG_INFO_HFSR_SHIFT  24

#endif
