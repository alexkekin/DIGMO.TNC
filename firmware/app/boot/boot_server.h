/* Bootloader command handling (HAL-free): flash access goes through boot_flash_ops_t. */
#ifndef BOOT_SERVER_H
#define BOOT_SERVER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "app_image.h"
#include "boot_proto.h"

#define BOOT_PAGE_SIZE 2048u

typedef struct {
    bool (*erase_page)(void *ctx, uint32_t page_index);                        /* index inside the region, 0..53 */
    bool (*program)(void *ctx, uint32_t offset, const uint8_t *p, uint32_t n); /* n multiple of 8 */
    const uint8_t *region; /* readable mapping of the region (flash, or RAM in tests) */
    void *ctx;
} boot_flash_ops_t;

typedef struct {
    boot_flash_ops_t ops;
    bool run_requested;
} boot_server_t;

/* Handles one decoded request; returns the encoded reply frame length (0 if it does not fit). */
size_t boot_server_handle(boot_server_t *s, uint8_t cmd, const uint8_t *payload, uint16_t len,
                          uint8_t *reply, size_t cap);

#endif
