#include "digi.h"

#include <string.h>

#include "crc16.h"

#define ADDR_LEN      7u
#define ADDR_MIN      2u    /* destination + source */
#define ADDR_MAX      10u   /* + up to 8 digipeaters */
#define ADDR_EXT      0x01u /* byte 6: last address of the field */
#define ADDR_H        0x80u /* byte 6 of a digipeater: has been repeated */
#define ADDR_SSID     0x1Eu /* byte 6: SSID bits */
#define CTRL_UI       0x03u
#define PID_NO_L3     0xF0u

static const ax25_call_t k_wide1_1 = { { 'W', 'I', 'D', 'E', '1', ' ' }, 1 };

void digi_init(digi_t *d, const ax25_call_t *mycall)
{
    memset(d, 0, sizeof *d);
    d->call = *mycall;
    ax25_call_to_addr(mycall, d->mycall);
}

/* Number of addresses (2..ADDR_MAX) or 0 if the address field is malformed. */
static size_t count_addresses(const uint8_t *frame, size_t len)
{
    for (size_t n = 1; n <= ADDR_MAX; n++) {
        if (n * ADDR_LEN > len) {
            return 0;
        }
        if (frame[n * ADDR_LEN - 1] & ADDR_EXT) {
            return n >= ADDR_MIN ? n : 0;
        }
    }
    return 0;
}

/* CRC-16 of destination + source (byte 6 reduced to the SSID) + everything after the
 * address field: the frame without its path and H/C/extension bits. */
static uint16_t fingerprint(const uint8_t *frame, size_t len, size_t addr_end)
{
    uint8_t ds[2 * ADDR_LEN];
    memcpy(ds, frame, sizeof ds);
    ds[ADDR_LEN - 1] &= ADDR_SSID;
    ds[2 * ADDR_LEN - 1] &= ADDR_SSID;
    uint16_t crc = crc16_update(CRC16_INIT, ds, sizeof ds);
    crc = crc16_update(crc, frame + addr_end, len - addr_end);
    return (uint16_t)(crc ^ 0xFFFFu);
}

/* True if fp was recorded within DIGI_DUPE_MS; otherwise records it (free slot or oldest). */
static bool seen_or_record(digi_t *d, uint16_t fp, uint32_t now)
{
    size_t victim = 0;
    uint32_t victim_age = 0;
    bool have_free = false;
    for (size_t i = 0; i < DIGI_DUPE_SLOTS; i++) {
        if (!d->dupe[i].used) {
            if (!have_free) {
                have_free = true;
                victim = i;
            }
            continue;
        }
        uint32_t age = (uint32_t)(now - d->dupe[i].t);
        if (d->dupe[i].fp == fp && age < DIGI_DUPE_MS) {
            return true;
        }
        if (!have_free && age >= victim_age) {
            victim_age = age;
            victim = i;
        }
    }
    d->dupe[victim].fp = fp;
    d->dupe[victim].t = now;
    d->dupe[victim].used = true;
    return false;
}

bool digi_process(digi_t *d, const uint8_t *frame, size_t len, uint32_t now_ms,
                  uint8_t *out, size_t max, size_t *out_len)
{
    size_t n = count_addresses(frame, len);
    size_t addr_end = n * ADDR_LEN;
    if (n == 0 || len < addr_end + 2u || frame[addr_end] != CTRL_UI ||
        frame[addr_end + 1u] != PID_NO_L3 || ax25_call_match_addr(&d->call, frame + ADDR_LEN)) {
        d->stats.ignored++;
        return false;
    }

    size_t hop = ADDR_MIN;
    while (hop < n && (frame[hop * ADDR_LEN + ADDR_LEN - 1] & ADDR_H)) {
        hop++;
    }
    const uint8_t *a = frame + hop * ADDR_LEN;
    bool is_me = hop < n && ax25_call_match_addr(&d->call, a);
    bool is_wide = hop < n && !is_me && ax25_call_match_addr(&k_wide1_1, a);
    if ((!is_me && !is_wide) || len > max) {
        d->stats.ignored++;
        return false;
    }

    if (seen_or_record(d, fingerprint(frame, len, addr_end), now_ms)) {
        d->stats.dupes++;
        return false;
    }

    if (out != NULL) {
        memcpy(out, frame, len);
        uint8_t *o = out + hop * ADDR_LEN;
        if (is_wide) {
            memcpy(o, d->mycall, ADDR_LEN - 1);
            o[ADDR_LEN - 1] = (uint8_t)(d->mycall[ADDR_LEN - 1] | (a[ADDR_LEN - 1] & ADDR_EXT));
        }
        o[ADDR_LEN - 1] |= ADDR_H;
    }
    *out_len = len;
    d->stats.repeated++;
    return true;
}
