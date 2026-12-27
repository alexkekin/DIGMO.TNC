/* Names and kinds of the modem statistics ids (CUSTOM_KISS.md, "Statistics (0xC4)"). */
#ifndef DIGMO_STAT_NAMES_H
#define DIGMO_STAT_NAMES_H

#include <stdint.h>

typedef enum { STAT_COUNTER, STAT_GAUGE } stat_kind_t;

typedef struct {
    const char *name;
    stat_kind_t kind;
} stat_info_t;

/* NULL for id 0 and unknown ids. */
const stat_info_t *stat_info(uint8_t id);

#endif
