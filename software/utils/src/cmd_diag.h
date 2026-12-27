/* Safe-mode and reset-record report (statistics ids 58..73, CUSTOM_KISS.md). */
#ifndef DIGMO_CMD_DIAG_H
#define DIGMO_CMD_DIAG_H

#include <stdbool.h>
#include <stdio.h>

#include "cmd.h"
#include "link.h"

/* Fetches the statistics and prints the report: the safe-mode banner with the last failed
   start when the modem is in safe mode, or the record of a crash after start-up otherwise
   (nothing when there is none). *safe (may be NULL) tells whether the modem is in safe mode.
   Returns 0 when the statistics were read, otherwise a DIGMO_EXIT_* code (an old firmware
   without statistics: nothing printed, *safe false). */
int diag_report(link_t *l, const cmd_ctx_t *c, FILE *out, bool *safe);

/* After a command timed out: when the modem is in safe mode prints
   "not available in safe mode (see digmo info)", marks the failure explained and returns true. */
bool diag_safe_hint(link_t *l, const cmd_ctx_t *c, FILE *out);

#endif
