/* Commands info, get, set, save, reset-rx. All output (messages too) goes to `out`;
   they return a DIGMO_EXIT_* code. */
#ifndef DIGMO_CMD_SETTINGS_H
#define DIGMO_CMD_SETTINGS_H

#include <stdbool.h>
#include <stdio.h>

#include "cmd.h"
#include "link.h"
#include "values.h"

/* Reads every setting on port 0: C1 81 (modem), 0D 19 0C 1B 52 50 (audio/ptt), 21..25 (KISS).
   Returns a DIGMO_EXIT_* code. */
int settings_read(link_t *l, const cmd_ctx_t *c, int raw[SET_COUNT]);

int cmd_info(link_t *l, const cmd_ctx_t *c, FILE *out);
int cmd_get(link_t *l, const cmd_ctx_t *c, FILE *out, bool verbose);
int cmd_set(link_t *l, const cmd_ctx_t *c, FILE *out, int argc, char **argv);
int cmd_save(link_t *l, const cmd_ctx_t *c, FILE *out);
int cmd_reset_rx(link_t *l, const cmd_ctx_t *c, FILE *out);

/* bt status | bt bridge <1=app, 2=eeprom, 3=flash> */
int cmd_bt(link_t *l, const cmd_ctx_t *c, FILE *out, bool bridge, uint8_t bridge_mode);

#endif
