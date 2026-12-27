/* Loopback test: the modem sends test frames without PTT and checks them on its own receiver. */
#ifndef DIGMO_CMD_LOOPBACK_H
#define DIGMO_CMD_LOOPBACK_H

#include <stdint.h>
#include <stdio.h>

#include "cmd.h"
#include "link.h"

/* Runs at the modem's configured speed (queried via C1 81); mode 0 = internal ADC routing,
 * 1 = pins (PA2 -> PA0); count 1..255. Ctrl+C stops the test and prints the partial result.
 * Exit DIGMO_EXIT_TEST if ok < sent, overruns > 0 or the modem refused. */
int cmd_loopback(link_t *l, const cmd_ctx_t *c, FILE *out, uint8_t mode, uint8_t count);

#endif
