/* AX.25 frame -> TNC2 text (PC tools and tests only). */
#ifndef TNC2_H
#define TNC2_H

#include <stddef.h>
#include <stdint.h>

/* Format "SRC>DST,DIGI1*,DIGI2:info" from a frame without FCS. SSID 0 is omitted. A
 * digipeater whose H-bit is set gets a '*' (every repeated one is marked, unlike Dire
 * Wolf which marks only the last). Bytes outside 0x20..0x7E in the info are printed as
 * <0xNN>. Output is NUL-terminated and truncated to cap-1 chars. Returns the number of
 * chars written (excluding NUL), or -1 if the address field is malformed or cap == 0. */
int tnc2_format(const uint8_t *frame, size_t len, char *out, size_t cap);

#endif /* TNC2_H */
