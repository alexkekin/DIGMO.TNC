#include "app_image.h"

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void wr32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

/* Nibble table of the reflected polynomial 0xEDB88320 (64 B: the bootloader is size-limited). */
static const uint32_t k_tab[16] = {
    0x00000000u, 0x1DB71064u, 0x3B6E20C8u, 0x26D930ACu, 0x76DC4190u, 0x6B6B51F4u,
    0x4DB26158u, 0x5005713Cu, 0xEDB88320u, 0xF00F9344u, 0xD6D6A3E8u, 0xCB61B38Cu,
    0x9B64C2B0u, 0x86D3D2D4u, 0xA00AE278u, 0xBDBDF21Cu,
};

uint32_t app_crc32_update(uint32_t crc, const uint8_t *p, size_t n)
{
    while (n--) {
        crc ^= *p++;
        crc = (crc >> 4) ^ k_tab[crc & 15u];
        crc = (crc >> 4) ^ k_tab[crc & 15u];
    }
    return crc;
}

uint32_t app_image_crc(const uint8_t *img, uint32_t length)
{
    uint32_t c = app_crc32_update(0xFFFFFFFFu, img, APP_DESC_OFFSET);
    c = app_crc32_update(c, img + APP_DESC_OFFSET + sizeof(app_desc_t),
                         length - APP_DESC_OFFSET - sizeof(app_desc_t));
    return ~c;
}

void app_desc_fill(uint8_t *img, uint32_t length)
{
    uint8_t *d = img + APP_DESC_OFFSET;
    wr32(d, APP_DESC_MAGIC);
    wr32(d + 4, length);
    wr32(d + 12, ~APP_DESC_MAGIC);
    wr32(d + 8, app_image_crc(img, length));
}

app_check_t app_image_check(const uint8_t *img, uint32_t avail, uint32_t base)
{
    if (avail < APP_DESC_OFFSET + sizeof(app_desc_t)) {
        return APP_NO_DESC;
    }
    const uint8_t *d = img + APP_DESC_OFFSET;
    if (rd32(d) != APP_DESC_MAGIC || rd32(d + 12) != ~APP_DESC_MAGIC) {
        return APP_NO_DESC;
    }
    uint32_t length = rd32(d + 4);
    uint32_t lim = avail < APP_REGION_SIZE ? avail : APP_REGION_SIZE;
    if (length < APP_DESC_OFFSET + sizeof(app_desc_t) || length > lim) {
        return APP_BAD_LENGTH;
    }
    if (app_image_crc(img, length) != rd32(d + 8)) {
        return APP_BAD_CRC;
    }
    uint32_t sp = rd32(img);
    uint32_t reset = rd32(img + 4);
    if (sp <= APP_RAM_START || sp > APP_RAM_END || !(reset & 1u) || (reset & ~1u) < base ||
        (reset & ~1u) - base >= length) {
        return APP_BAD_VECTORS;
    }
    return APP_OK;
}
