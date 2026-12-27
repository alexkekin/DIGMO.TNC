/*
 * AX.25 callsign helper: text <-> struct <-> 7-byte on-air address field.
 * A callsign is 1..6 characters A-Z/0-9 (lower case is folded) with an optional
 * "-0".."-15" SSID. An all-zero struct means "no callsign".
 */
#ifndef AX25_CALL_H
#define AX25_CALL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    char call[6];   /* upper case, space padded; all zero = none */
    uint8_t ssid;   /* 0..15 */
} ax25_call_t;

/* Parse len bytes of text (not necessarily NUL-terminated). len 0 -> none, true.
 * out is written only on success. */
bool ax25_call_parse(const char *text, size_t len, ax25_call_t *out);

/* "N0CALL-1", "N0CALL" (SSID 0); none -> 0. Returns the length written; the
 * result is NUL-terminated if there is room (the length excludes the NUL). */
size_t ax25_call_format(const ax25_call_t *c, char *out, size_t max);

bool ax25_call_is_set(const ax25_call_t *c);

/* none, or 1..6 chars [A-Z0-9] followed by spaces only, SSID <= 15 */
bool ax25_call_valid(const ax25_call_t *c);

/* APRS path alias that must never be a station's own call: WIDE<digit>, TRACE[<digit>], RELAY
 * (any SSID). Plain WIDE, WIDE<letter> and longer calls are not aliases. none -> false. */
bool ax25_call_is_alias(const ax25_call_t *c);

/* Address field: chars << 1, byte 6 = 0x60 | ssid << 1 (H/C/extension bits clear). */
void ax25_call_to_addr(const ax25_call_t *c, uint8_t addr[7]);

/* Compares call and SSID; ignores the H/C and extension bits. */
bool ax25_call_match_addr(const ax25_call_t *c, const uint8_t addr[7]);

#endif /* AX25_CALL_H */
