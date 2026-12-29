/* Conversions between raw modem values and human units. Portable, no I/O. */
#ifndef DIGMO_VALUES_H
#define DIGMO_VALUES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
    SET_MODEM,
    SET_INPUT_GAIN,
    SET_INPUT_TWIST,
    SET_OUTPUT_GAIN,
    SET_OUTPUT_TWIST,
    SET_PASSALL,
    SET_PTT,
    SET_TXDELAY,
    SET_PERSIST,
    SET_SLOTTIME,
    SET_TXTAIL,
    SET_DUPLEX,
    SET_M17_CAN,
    SET_M17_TX_INVERT,
    SET_FX25,
    SET_COUNT
} setting_id_t;

typedef struct {
    setting_id_t id;
    int raw;
} setting_t;

/* True for the standard KISS parameters (txdelay..duplex). */
bool values_is_kiss_param(setting_id_t id);
/* "modem", "input-gain", "txdelay", ... */
const char *values_name(setting_id_t id);
/* Parses "name=value". On failure returns false and writes a message to err. */
bool values_parse_setting(const char *arg, setting_t *out, char *err, size_t errlen);
/* Formats a raw value with its human-readable form. */
void values_format(setting_id_t id, int raw, char *buf, size_t n);
/* vpp / 65520 * 100 */
double values_level_pct(uint16_t vpp);
/* 20 log10(vpp / 65520); vpp 0 gives -INFINITY. */
double values_level_dbfs(uint16_t vpp);
/* q8 / 256.0 */
double values_twist_db(int16_t q8);

#endif
