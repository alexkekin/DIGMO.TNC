/* AX.25 frame formatting for the monitor command (frames without FCS). */
#ifndef DIGMO_AX25_FMT_H
#define DIGMO_AX25_FMT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

/* Header line, e.g. "R3ABC-9>APDR16,WIDE1-1*,WIDE2-1 UI pid=F0 len=58".
   Returns false (out = "") if the frame is not decodable. *info_off = start of info field
   (== len when there is none). */
bool ax25_format_header(const uint8_t *f, size_t len, char *out, size_t max, size_t *info_off);

/* Info field: printable 0x20..0x7E as is, everything else "<0xNN>"; lines of at most
   `width` columns after `indent`; never splits a "<0xNN>". */
void ax25_format_info(FILE *out, const uint8_t *info, size_t n, const char *indent, int width);

/* Hex dump: "<indent>0000  C0 06 ...", 16 bytes per line. */
void ax25_format_hex(FILE *out, const uint8_t *data, size_t n, const char *indent);

#endif
