/*
 * AX.25 frame check sequence: CRC-16/X-25 (CCITT polynomial, bit-reflected 0x8408,
 * init 0xFFFF, final XOR 0xFFFF). Transmitted low byte first.
 */
#ifndef CRC16_H
#define CRC16_H

#include <stddef.h>
#include <stdint.h>

#define CRC16_INIT    0xFFFFu
#define CRC16_RESIDUE 0xF0B8u  /* crc16_update over data + received FCS when the frame is intact */

/* Running update without final XOR. Start with CRC16_INIT. */
uint16_t crc16_update(uint16_t crc, const uint8_t *data, size_t len);

/* One byte of crc16_update, inline (the HDLC receiver steps its running CRC once per byte,
 * and crc16.c is compiled outside LTO). Same result as crc16_update(crc, &b, 1). */
#ifdef CRC16_SMALL
static inline uint16_t crc16_byte(uint16_t crc, uint8_t b)
{
    return crc16_update(crc, &b, 1u);
}
#else
extern const uint16_t crc16_table[256];
static inline uint16_t crc16_byte(uint16_t crc, uint8_t b)
{
    return (uint16_t)((crc >> 8) ^ crc16_table[(crc ^ b) & 0xFFu]);
}
#endif

/* FCS of a buffer (init, update, final XOR). */
uint16_t crc16_fcs(const uint8_t *data, size_t len);

#endif /* CRC16_H */
