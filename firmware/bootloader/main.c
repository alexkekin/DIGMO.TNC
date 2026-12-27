/* DIGMO USB CDC bootloader (0x08000000, 16 KB). At every reset it decides (app/boot/boot_handoff)
 * whether to start the application at APP_BASE or to stay and serve the flash protocol
 * (app/boot/boot_proto, boot_server) on the CDC port. Clock: HSI 16 MHz from reset, HSI48 + CRS
 * for USB only while staying. Never touches RCC_CSR (the application reads the reset cause from
 * it), the option bytes, the IWDG or the settings pages (62/63). */
#include <stdbool.h>
#include <stdint.h>

#include "stm32g4xx_hal.h"

#include "app_image.h"
#include "boot_flash.h"
#include "boot_handoff.h"
#include "boot_main.h"
#include "boot_proto.h"
#include "boot_server.h"
#include "usbd_cdc_if.h"

/* User key of the WeAct STM32G431 CoreBoard: PC13. WeAct's own example for this board
 * (github.com/WeActStudio/WeActStudio.STM32G431CoreBoard, Examples/01-Blink/Core/Src/board.c,
 * board_button_init / board_button_getstate) configures KEY = PC13 as an input with
 * GPIO_PULLDOWN and reads "pressed" as GPIO_PIN_SET, i.e. the key connects PC13 to 3V3. The
 * schematic PDF (Hardware/QFP48/WeAct-STM32G431CxTxCoreBoard_Long_V10 SchDoc.pdf) could not be
 * rendered here: verify on the board. The pull-down also keeps a floating pin "not pressed". */
#define BOOT_KEY_PORT          GPIOC
#define BOOT_KEY_PIN           GPIO_PIN_13 /* input, pull-down (gpio_init: MODE13/PUPD13 masks) */
#define BOOT_KEY_PRESSED_LEVEL 1
#define BOOT_KEY_SETTLE_MS     2u /* internal pull charging the pin */

#define LED_PORT GPIOA
#define LED_PIN  GPIO_PIN_8 /* module LED, active high (gpio_init: MODE8 mask) */

#define LED_PERIOD_MS  500u
#define LED_FLASH_MS   60u
#define RUN_TX_WAIT_MS 50u  /* RUN reply leaves the IN endpoint */
#define RUN_DETACH_MS  100u /* the host sees the detach before the application re-attaches */

static boot_handoff_t *handoff(void)
{
    /* Below the bootloader RAM (0x20000010..) and the application RAM: nothing else uses it.
     * Every write is followed by __DSB() before a reset or a jump. */
    return (boot_handoff_t *)BOOT_HANDOFF_ADDR;
}

void Error_Handler(void)
{
    NVIC_SystemReset(); /* no IWDG here: a reset is the only way out */
}

/* Register-level (HAL_GPIO_Init costs ~400 B of the 16 KB). Reset state: GPIOA PA8 input, no
 * pull, low speed, push-pull; GPIOC PC13 analog. */
static void gpio_init(void)
{
    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_GPIOC_CLK_ENABLE();

    LED_PORT->BRR = LED_PIN; /* low before it becomes an output */
    MODIFY_REG(LED_PORT->MODER, GPIO_MODER_MODE8, GPIO_MODER_MODE8_0); /* output */

    MODIFY_REG(BOOT_KEY_PORT->PUPDR, GPIO_PUPDR_PUPD13, GPIO_PUPDR_PUPD13_1); /* pull-down */
    CLEAR_BIT(BOOT_KEY_PORT->MODER, GPIO_MODER_MODE13); /* input */
}

static bool key_pressed(void)
{
    HAL_Delay(BOOT_KEY_SETTLE_MS);
    GPIO_PinState level = BOOT_KEY_PRESSED_LEVEL ? GPIO_PIN_SET : GPIO_PIN_RESET;
    return HAL_GPIO_ReadPin(BOOT_KEY_PORT, BOOT_KEY_PIN) == level;
}

/* Valid descriptor, CRC and vectors, and no uncorrectable ECC error on the way. */
static bool image_valid(void)
{
    boot_ecc_error = false;
    bool ok = app_image_check((const uint8_t *)APP_BASE, APP_REGION_SIZE, APP_BASE) == APP_OK;
    __DSB(); /* the last flash read and a pending NMI complete before the flag is read */
    __ISB();
    return ok && !boot_ecc_error;
}

/* HSI48 for the USB kernel clock, trimmed to the host's SOF by the CRS (as safe_clock_config in
 * app/board/diag_board.c, minus the LSI: no IWDG here). SYSCLK stays on HSI 16 MHz from reset,
 * flash latency 0. HSI48 is switched on directly: HAL_RCC_OscConfig alone costs ~1 KB of the
 * 16 KB, and enabling HSI48 is all it would do here. */
#define HSI48_TIMEOUT_MS 10u /* HSI48 starts in ~2.5 us (datasheet) */

static void usb_clock_start(void)
{
    __HAL_RCC_HSI48_ENABLE();
    uint32_t t0 = HAL_GetTick();
    while (__HAL_RCC_GET_FLAG(RCC_FLAG_HSI48RDY) == 0u) {
        if (HAL_GetTick() - t0 > HSI48_TIMEOUT_MS) {
            Error_Handler();
        }
    }

    RCC_CRSInitTypeDef crs = {0};
    __HAL_RCC_CRS_CLK_ENABLE();
    crs.Prescaler = RCC_CRS_SYNC_DIV1;
    crs.Source = RCC_CRS_SYNC_SOURCE_USB;
    crs.Polarity = RCC_CRS_SYNC_POLARITY_RISING;
    crs.ReloadValue = __HAL_RCC_CRS_RELOADVALUE_CALCULATE(48000000U, 1000U);
    crs.ErrorLimitValue = RCC_CRS_ERRORLIMIT_DEFAULT;
    crs.HSI48CalibrationValue = RCC_CRS_HSI48CALIBRATION_DEFAULT;
    HAL_RCCEx_CRSConfig(&crs);
}

/* Starts the application as if from reset: peripherals back to reset state, no interrupt
 * enabled or pending, VTOR and MSP from its vector table, PRIMASK cleared (the application's
 * HAL_Init/SystemClock_Config rely on the TIM7 tick interrupt before the scheduler starts, as
 * after a real reset).
 * HAL_RCC_DeInit is deliberately not called: it sets RCC_CSR_RMVF and would wipe the reset cause
 * the application reads. It is not needed either: SYSCLK is still HSI 16 MHz with all prescalers
 * at 1 and flash latency 0 (the reset values); only HSI48 may stay on, and the application's own
 * clock setup turns it on anyway. */
static void __attribute__((noreturn)) jump_to_app(void)
{
    const volatile uint32_t *vec = (const volatile uint32_t *)APP_BASE;
    uint32_t sp = vec[0];
    uint32_t pc = vec[1]; /* Thumb bit set (checked by app_image_check) */

    __disable_irq();
    (void)HAL_DeInit(); /* reset pulses on AHB/APB: GPIO, USB, CRS, PWR, flash interface */
    SysTick->CTRL = 0u;
    SysTick->LOAD = 0u;
    SysTick->VAL = 0u;
    SCB->ICSR = SCB_ICSR_PENDSTCLR_Msk | SCB_ICSR_PENDSVCLR_Msk;
    for (uint32_t i = 0; i < sizeof NVIC->ICER / sizeof NVIC->ICER[0]; i++) {
        NVIC->ICER[i] = 0xFFFFFFFFu;
        NVIC->ICPR[i] = 0xFFFFFFFFu;
    }
    SCB->VTOR = APP_BASE;
    __DSB();
    __ISB();
    __set_CONTROL(0u); /* privileged, MSP, FPCA clear */
    __ISB();
    /* Nothing can fire now: every NVIC line is disabled and cleared and SysTick is off. */
    __enable_irq();
    __asm volatile("msr msp, %0\n\t"
                   "bx %1\n\t" ::"r"(sp),
                   "r"(pc)
                   : "memory");
    __builtin_unreachable();
}

/* Two 60 ms flashes every 500 ms: "waiting in the bootloader". */
static void led_update(void)
{
    uint32_t t = HAL_GetTick() % LED_PERIOD_MS;
    bool on = t < LED_FLASH_MS || (t >= 2u * LED_FLASH_MS && t < 3u * LED_FLASH_MS);
    HAL_GPIO_WritePin(LED_PORT, LED_PIN, on ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

static boot_dec_t dec;
static boot_server_t server;
static uint8_t reply[32]; /* longest reply: HELLO, 7 + 17 bytes */

/* After the RUN reply: let it reach the host, detach, then start the image just verified. */
static void __attribute__((noreturn)) finish_run(void)
{
    uint32_t t0 = HAL_GetTick();
    while (cdc_tx_busy() && HAL_GetTick() - t0 < RUN_TX_WAIT_MS) {
    }
    cdc_stop();
    HAL_Delay(RUN_DETACH_MS);
    if (!image_valid()) {
        NVIC_SystemReset(); /* cannot happen after a RUN reply OK; the next boot stays here */
    }
    /* A freshly written image gets the full BOOT_CRASH_LIMIT starts. */
    boot_handoff_clear_attempts(handoff());
    __DSB();
    jump_to_app();
}

static void __attribute__((noreturn)) stay(boot_reason_t reason)
{
    usb_clock_start();
    cdc_start();
    boot_dec_init(&dec);
    server.ops = boot_flash_ops;
    server.run_requested = false;

    bool configured_ever = false;
    size_t reply_len = 0;
    for (;;) {
        led_update();
        if (cdc_configured()) {
            configured_ever = true;
        }
        if (boot_should_retry(reason, configured_ever, HAL_GetTick())) {
            /* Crash-loop stay with no USB host for 30 s (stand-alone digipeater on J2): try
             * the application again. */
            boot_handoff_clear_attempts(handoff());
            __DSB();
            NVIC_SystemReset();
        }
        if (cdc_resync()) {
            /* USB reset / re-enumeration: a frame cut by it must not be stitched onto the new
             * session's bytes, and a pending reply (even to RUN) belongs to a host that is gone. */
            boot_dec_init(&dec);
            reply_len = 0;
            server.run_requested = false;
        }
        if (reply_len != 0u) {
            uint8_t st = CDC_Transmit_FS(reply, (uint16_t)reply_len);
            if (st == USBD_BUSY) {
                continue; /* the previous IN transfer is still in flight */
            }
            reply_len = 0; /* sent, or no host to send it to */
            if (st == USBD_OK && server.run_requested) {
                finish_run();
            }
            server.run_requested = false;
        }
        /* One byte at a time: a decoded frame stops the intake until its reply is queued, and
         * the reply buffer is reused only once the IN transfer has completed. cdc_resync()
         * before every read: bytes of a new session sit after discard_to, so they are read only
         * after the resync has restarted the decoder (a byte read just before a re-init is an
         * old one, and the next resync discards the frame it belonged to). */
        uint8_t b;
        while (reply_len == 0u && !cdc_tx_busy()) {
            if (cdc_resync()) {
                boot_dec_init(&dec);
                continue;
            }
            if (cdc_read(&b, 1u) != 1u) {
                break;
            }
            if (boot_dec_byte(&dec, b) == 1) {
                reply_len = boot_server_handle(&server, dec.cmd, dec.buf, dec.len, reply,
                                               sizeof reply);
                if (reply_len == 0u) {
                    server.run_requested = false; /* no reply, no run */
                }
            }
        }
    }
}

int main(void)
{
    HAL_Init(); /* SysTick 1 ms at HSI 16 MHz, flash caches as in hal_conf */
    gpio_init();
    bool key = key_pressed();
    bool image_ok = image_valid();
    boot_reason_t r = boot_decide(handoff(), key, image_ok);
    __DSB(); /* attempts counted before the application can crash */
    if (r == BOOT_RUN) {
        jump_to_app();
    }
    stay(r);
}
