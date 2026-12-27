#include "diag_board.h"

#include <stddef.h>

#include "app_image.h"
#include "kiss_hw.h"
#include "main.h"

#include "FreeRTOS.h"
#include "task.h"

/* Survives a system or IWDG reset: neither loaded nor zeroed by the startup code. The linker
 * script (cmake/app.ld) has no .noinit rule, so the orphan section lands after .bss; the post-build
 * check (cmake/check_noinit.cmake) fails the build if it is ever placed anywhere else. */
static diag_store_t diag_store __attribute__((noinit));

static bool safe_mode;

/* Hash of the flashed image (application start (APP_BASE) to the end of the load image: code, rodata and the
 * initial values of .data), so a DFU reflash of a changed image (a pin reset, no power cycle)
 * never inherits the old record or safe mode. The settings pages (62/63, from 0x0801F000) lie
 * above the image and are excluded; the end is clamped to them. Cost: ~70 KB = ~17.7K words,
 * a few ms at the 16 MHz reset clock (HSI), before the IWDG starts. */
extern uint32_t _sidata, _sdata, _edata; /* linker script */

#define IMAGE_LIMIT (APP_BASE + APP_REGION_SIZE) /* 0x0801F000: the settings pages */

static uint32_t build_id(void)
{
    uintptr_t end = (uintptr_t)&_sidata + ((uintptr_t)&_edata - (uintptr_t)&_sdata);
    end = (end + 3u) & ~(uintptr_t)3u;
    if (end > IMAGE_LIMIT) {
        end = IMAGE_LIMIT;
    }
    return diag_hash_words((const uint32_t *)APP_BASE, (end - APP_BASE) / 4u);
}

bool diag_board_boot(void)
{
    uint32_t csr = RCC->CSR;
    SET_BIT(RCC->CSR, RCC_CSR_RMVF); /* the next reset reports only its own cause */
    safe_mode = diag_boot(&diag_store, diag_cause_from_csr(csr), build_id());
    return safe_mode;
}

bool diag_safe_mode(void)
{
    return safe_mode;
}

const diag_store_t *diag_board_store(void)
{
    return &diag_store;
}

/* The io and modem tasks mark stages concurrently (read-modify-write of the stage bits). */
static bool lock(void)
{
    if (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) {
        taskENTER_CRITICAL();
        return true;
    }
    return false;
}

static void unlock(bool locked)
{
    if (locked) {
        taskEXIT_CRITICAL();
    }
}

void diag_board_stage(uint16_t bits)
{
    bool l = lock();
    diag_stage(&diag_store, bits);
    unlock(l);
}

void diag_board_stable(void)
{
    bool l = lock();
    diag_stable(&diag_store);
    unlock(l);
}

void diag_board_error(uint32_t caller)
{
    diag_fault(&diag_store, DIAG_FAULT_ERROR_HANDLER, caller, 0u, 0u, 0u, 0u);
}

void diag_board_stack_overflow(const char *task)
{
    uint32_t name = 0u;
    for (unsigned i = 0; task != NULL && i < 4u && task[i] != '\0'; i++) {
        name |= (uint32_t)(uint8_t)task[i] << (8u * i);
    }
    diag_fault(&diag_store, DIAG_FAULT_STACK, 0u, 0u, 0u, 0u, name);
}

void diag_board_nmi(uint32_t eccr)
{
    diag_fault(&diag_store, DIAG_FAULT_NMI, 0u, 0u, 0u, 0u, eccr);
}

void diag_board_note_wd(unsigned mask)
{
    diag_note_wd(&diag_store, (uint8_t)mask); /* a single byte store: no lock needed */
}

void diag_board_note_load(uint32_t blocks, uint32_t cycles)
{
    diag_note_load(&diag_store, blocks, cycles);
}

void diag_board_note_uptime(uint32_t ms)
{
    diag_note_uptime(&diag_store, ms);
}

void safe_clock_config(void)
{
    RCC_OscInitTypeDef osc = {0};
    RCC_ClkInitTypeDef clk = {0};

    /* HSI (16 MHz) runs from reset; only USB and IWDG oscillators are added. */
    osc.OscillatorType = RCC_OSCILLATORTYPE_HSI48 | RCC_OSCILLATORTYPE_LSI;
    osc.HSI48State = RCC_HSI48_ON;
    osc.LSIState = RCC_LSI_ON;
    osc.PLL.PLLState = RCC_PLL_NONE;
    if (HAL_RCC_OscConfig(&osc) != HAL_OK) {
        Error_Handler();
    }

    /* Also updates SystemCoreClock and re-arms the HAL time base (TIM7); FreeRTOS reads
     * SystemCoreClock (configCPU_CLOCK_HZ) when the scheduler starts. */
    clk.ClockType = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK | RCC_CLOCKTYPE_PCLK1 |
                    RCC_CLOCKTYPE_PCLK2;
    clk.SYSCLKSource = RCC_SYSCLKSOURCE_HSI;
    clk.AHBCLKDivider = RCC_SYSCLK_DIV1;
    clk.APB1CLKDivider = RCC_HCLK_DIV1;
    clk.APB2CLKDivider = RCC_HCLK_DIV1;
    if (HAL_RCC_ClockConfig(&clk, FLASH_LATENCY_0) != HAL_OK) {
        Error_Handler();
    }
}

/* ---- Fault handlers ------------------------------------------------------------------------
 * Naked stubs (the stack may be corrupt): pick the stacked frame from MSP or PSP by EXC_RETURN
 * bit 2 (LR in the handler) and jump to diag_fault_entry(frame, kind) without touching the
 * stack; it records the fault and resets the board. They override the weak handlers of
 * startup_stm32g431xx.s. */

extern uint32_t _estack; /* linker script: top of RAM */

#define RAM_START 0x20000000u
#define FRAME_WORDS 8u /* r0-r3, r12, lr, pc, xpsr (an FPU frame extends it upwards) */

void diag_fault_entry(const uint32_t *frame, uint32_t kind) __attribute__((used, noreturn));

void diag_fault_entry(const uint32_t *frame, uint32_t kind)
{
    uint32_t cfsr = SCB->CFSR;
    uint32_t hfsr = SCB->HFSR;
    uint32_t addr = 0u;
    if (cfsr & SCB_CFSR_MMARVALID_Msk) {
        addr = SCB->MMFAR;
    } else if (cfsr & SCB_CFSR_BFARVALID_Msk) {
        addr = SCB->BFAR;
    }
    /* Read the frame only if it lies in RAM: a wild stack pointer would fault again (lockup). */
    uint32_t pc = 0u;
    uint32_t lr = 0u;
    uint32_t f = (uint32_t)frame;
    if ((f & 3u) == 0u && f >= RAM_START && f <= (uint32_t)&_estack - 4u * FRAME_WORDS) {
        lr = frame[5];
        pc = frame[6];
    }
    diag_fault(&diag_store, (diag_fault_t)kind, pc, lr, cfsr, hfsr, addr);
    __disable_irq();
    NVIC_SystemReset(); /* next boot: cause SOFTWARE, fault kind in the record */
    for (;;) {
        /* not reached */
    }
}

/* The kind is an immediate in the stub: keep it in step with diag_fault_t. */
_Static_assert(DIAG_FAULT_HARD == 2, "HardFault stub kind");
_Static_assert(DIAG_FAULT_MEMMANAGE == 3, "MemManage stub kind");
_Static_assert(DIAG_FAULT_BUS == 4, "BusFault stub kind");
_Static_assert(DIAG_FAULT_USAGE == 5, "UsageFault stub kind");

#define FAULT_STUB(name, kind)                      \
    void name(void) __attribute__((naked));         \
    void name(void)                                 \
    {                                               \
        __asm volatile("movs r1, #" #kind "\n\t"    \
                       "tst lr, #4\n\t"             \
                       "ite eq\n\t"                 \
                       "mrseq r0, msp\n\t"          \
                       "mrsne r0, psp\n\t"          \
                       "mrs r2, msp\n\t"            \
                       "ldr r3, =_sstack\n\t"       \
                       "adds r3, r3, #128\n\t"      \
                       "cmp r2, r3\n\t"             \
                       "blo 1f\n\t"                 \
                       "ldr r3, =_estack\n\t"       \
                       "cmp r2, r3\n\t"             \
                       "bls 2f\n\t"                 \
                       "1:\n\t"                     \
                       "ldr r3, =_estack\n\t"       \
                       "msr msp, r3\n\t"            \
                       "2:\n\t"                     \
                       "b diag_fault_entry\n\t");   \
    }

FAULT_STUB(HardFault_Handler, 2)
FAULT_STUB(MemManage_Handler, 3)
FAULT_STUB(BusFault_Handler, 4)
FAULT_STUB(UsageFault_Handler, 5)
