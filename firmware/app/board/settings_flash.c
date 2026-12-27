#include "settings_flash.h"

#include <string.h>

#include "main.h"
#include "diag_board.h"
#include "settings_log.h"

#define REGION_SIZE (2u * SETTINGS_LOG_PAGE)

static volatile bool ecc_hit; /* set by the NMI handler for an ECC error in the settings pages */
static volatile bool reading; /* flash_read is copying from the settings pages */

static uint32_t page_addr(unsigned page, uint32_t off)
{
    return SETTINGS_FLASH_ADDR + page * SETTINGS_LOG_PAGE + off;
}

static bool flash_read(void *ctx, unsigned page, uint32_t off, uint8_t *out, size_t n)
{
    (void)ctx;
    ecc_hit = false;
    reading = true;
    __DSB();
    memcpy(out, (const void *)page_addr(page, off), n);
    __DSB();
    reading = false;
    return !ecc_hit;
}

static bool flash_erase(void *ctx, unsigned page)
{
    (void)ctx;
    FLASH_EraseInitTypeDef e = { 0 };
    e.TypeErase = FLASH_TYPEERASE_PAGES;
    e.Banks = FLASH_BANK_1;
    e.Page = SETTINGS_FLASH_FIRST_PAGE + page;
    e.NbPages = 1u;
    uint32_t bad = 0u;
    return HAL_FLASHEx_Erase(&e, &bad) == HAL_OK;
}

static bool flash_program(void *ctx, unsigned page, uint32_t off, const uint8_t *data, size_t n)
{
    (void)ctx;
    for (size_t i = 0; i < n; i += 8u) {
        uint64_t dw;
        memcpy(&dw, &data[i], sizeof dw);
        if (HAL_FLASH_Program(FLASH_TYPEPROGRAM_DOUBLEWORD, page_addr(page, off + i), dw) !=
            HAL_OK) {
            return false;
        }
    }
    return true;
}

static const settings_log_ops_t ops = { flash_read, flash_erase, flash_program, NULL };

bool settings_flash_load(tnc_settings_t *out)
{
    return settings_log_load(&ops, out);
}

bool settings_flash_save(const tnc_settings_t *s)
{
    if (HAL_FLASH_Unlock() != HAL_OK) {
        return false;
    }
    __HAL_FLASH_CLEAR_FLAG(FLASH_FLAG_ALL_ERRORS);
    bool ok = settings_log_save(&ops, s);
    (void)HAL_FLASH_Lock();
    return ok;
}

/* CubeMX generates no NMI_Handler for this project (the startup file's is weak). */
void NMI_Handler(void)
{
    uint32_t eccr = FLASH->ECCR;
    if ((eccr & FLASH_ECCR_ECCD) != 0u) {
        /* ours while flash_read runs; the address (byte offset in the bank, unverified on the
         * board) is only a second check, so a misread ADDR_ECC cannot cause a reset loop */
        uint32_t addr = FLASH_BASE + (eccr & FLASH_ECCR_ADDR_ECC);
        if (reading || (addr >= SETTINGS_FLASH_ADDR && addr < SETTINGS_FLASH_ADDR + REGION_SIZE)) {
            FLASH->ECCR = eccr | FLASH_ECCR_ECCD; /* write 1 to clear */
            ecc_hit = true;
            return;
        }
    }
    diag_board_nmi(eccr); /* fatal: record it (digmo info), then wait for the IWDG */
    for (;;) {
        /* fatal: the IWDG resets the board */
    }
}
