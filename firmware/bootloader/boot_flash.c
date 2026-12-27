#include "boot_flash.h"

#include <string.h>

#include "stm32g4xx_hal.h"

_Static_assert(APP_BASE == FLASH_BASE + BOOT_FLASH_FIRST_PAGE * BOOT_PAGE_SIZE, "app base page");
_Static_assert(APP_BASE + APP_REGION_SIZE == FLASH_BASE + BOOT_FLASH_END_PAGE * BOOT_PAGE_SIZE,
               "app region ends at the settings pages");

static bool unlock(void)
{
    if (HAL_FLASH_Unlock() != HAL_OK) {
        return false;
    }
    __HAL_FLASH_CLEAR_FLAG(FLASH_FLAG_ALL_ERRORS);
    return true;
}

static bool erase_page(void *ctx, uint32_t page_index)
{
    (void)ctx;
    /* The server already limits the range; this guard keeps the bootloader itself (pages 0..7)
     * and the settings pages (62/63) out of reach whatever the caller passes. */
    if (page_index >= BOOT_FLASH_END_PAGE - BOOT_FLASH_FIRST_PAGE) {
        return false;
    }
    if (!unlock()) {
        return false;
    }
    FLASH_EraseInitTypeDef e = {0};
    e.TypeErase = FLASH_TYPEERASE_PAGES;
    e.Banks = FLASH_BANK_1;
    e.Page = BOOT_FLASH_FIRST_PAGE + page_index;
    e.NbPages = 1u;
    uint32_t bad = 0u;
    bool ok = HAL_FLASHEx_Erase(&e, &bad) == HAL_OK;
    (void)HAL_FLASH_Lock();
    return ok;
}

static bool program(void *ctx, uint32_t offset, const uint8_t *p, uint32_t n)
{
    (void)ctx;
    if ((offset & 7u) != 0u || (n & 7u) != 0u || offset > APP_REGION_SIZE ||
        n > APP_REGION_SIZE - offset) {
        return false;
    }
    if (!unlock()) {
        return false;
    }
    bool ok = true;
    for (uint32_t i = 0; i < n && ok; i += 8u) {
        uint64_t dw;
        memcpy(&dw, p + i, sizeof dw); /* the payload is not 8-byte aligned */
        ok = HAL_FLASH_Program(FLASH_TYPEPROGRAM_DOUBLEWORD, APP_BASE + offset + i, dw) == HAL_OK;
    }
    (void)HAL_FLASH_Lock();
    return ok;
}

const boot_flash_ops_t boot_flash_ops = {
    .erase_page = erase_page,
    .program = program,
    .region = (const uint8_t *)APP_BASE,
    .ctx = NULL,
};
