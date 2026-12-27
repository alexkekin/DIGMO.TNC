/* Command-line parsing (portable, no I/O besides messages on `err`). */
#ifndef DIGMO_CLI_H
#define DIGMO_CLI_H

#include <stdbool.h>
#include <stdio.h>

#include "cmd_audio.h"
#include "cmd_stats.h"

typedef enum {
    CMD_NONE, CMD_PORTS, CMD_INFO, CMD_GET, CMD_SET, CMD_SAVE, CMD_STATS,
    CMD_RESET_RX, CMD_LEVEL, CMD_ADJUST, CMD_TWIST, CMD_TONE, CMD_METER, CMD_LOOPBACK, CMD_MONITOR, CMD_FLASH,
    CMD_BT, CMD_VERSION, CMD_HELP
} cli_cmd_t;

typedef struct {
    cli_cmd_t cmd;
    const char *port;       /* -p, NULL = auto-detect */
    int timeout_ms;         /* -t; -1 = per-command defaults */
    bool verbose;           /* -v */
    int argc;               /* set: NAME=VALUE list */
    char **argv;
    stats_opts_t stats;
    bool stream;            /* level --stream */
    meter_action_t meter;   /* meter [on|off] */
    tone_t tone;
    int tone_time_s;        /* 1..15 */
    int lb_mode;            /* loopback --mode: 0 internal, 1 pins */
    int lb_count;           /* loopback --count: 1..255 */
    const char *log_path;   /* monitor -o */
    const char *flash_path; /* flash FILE */
    bool bt_bridge;         /* bt: true = bridge, false = status */
    int bt_mode;            /* bt bridge mode: 1 app, 2 eeprom, 3 flash */
    bool hex, all;
} cli_t;

/* Returns DIGMO_EXIT_OK, or DIGMO_EXIT_USAGE after a message and the usage text on err.
   CMD_HELP / CMD_VERSION are OK results; no command is a usage error. */
int cli_parse(int argc, char **argv, cli_t *out, FILE *err);

void cli_print_usage(FILE *f);

#endif
