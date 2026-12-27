/* Application image descriptor and CRC-32 (HAL-free; shared by bootloader, app and PC tools). */
#ifndef APP_IMAGE_H
#define APP_IMAGE_H

#include <stddef.h>
#include <stdint.h>

#define APP_BASE        0x08004000u
#define APP_REGION_SIZE 0x1B000u /* 110592, up to the settings pages */
#define APP_DESC_OFFSET 0x200u   /* after the 0x1D8-byte vector table */
#define APP_DESC_MAGIC  0x50504144u /* "DAPP" */
#define APP_RAM_START   0x20000000u
#define APP_RAM_END     0x20008000u

typedef struct {
    uint32_t magic;
    uint32_t length; /* image length in bytes, including the descriptor */
    uint32_t crc;    /* CRC-32 of the image without the descriptor bytes */
    uint32_t magic_inv;
} app_desc_t; /* 16 B, little endian in the image */

typedef enum { APP_OK, APP_NO_DESC, APP_BAD_LENGTH, APP_BAD_CRC, APP_BAD_VECTORS } app_check_t;

/* IEEE 802.3 reflected CRC-32; start with 0xFFFFFFFF, the caller finalises with ~. */
uint32_t app_crc32_update(uint32_t crc, const uint8_t *p, size_t n);
/* CRC over the image, skipping the 16 descriptor bytes. */
uint32_t app_image_crc(const uint8_t *img, uint32_t length);
/* Writes the descriptor (length, CRC) into img. */
void app_desc_fill(uint8_t *img, uint32_t length);
/* img = start of the region (vector table); avail = bytes readable; base = address of img. */
app_check_t app_image_check(const uint8_t *img, uint32_t avail, uint32_t base);

#endif
