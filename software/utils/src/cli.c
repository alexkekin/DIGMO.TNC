#include "cli.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "digmo.h"

void cli_print_usage(FILE *f)
{
    fputs(
"usage: digmo [-p PORT] [-t SECONDS] [-v] COMMAND [ARGS]\n"
"\n"
"  ports                       list candidate ports and which answer as DIGMO.TNC\n"
"  info                        hardware/firmware version, serial number, API, capabilities\n"
"  get                         all settings, in human units\n"
"  set NAME=VALUE ...          change settings in RAM, then read them back\n"
"  save                        write settings to flash\n"
"  stats [--watch N] [--raw]   all counters; --watch redraws every N s with deltas\n"
"  stats --reset               reset counters\n"
"  reset-rx                    re-initialise the receiver\n"
"  level [--stream]            input level once, or every 100 ms until Ctrl+C\n"
"  meter [on|off]              RX level setup mode (LED scale on DCD/RX/ERROR)\n"
"  adjust                      automatic input gain\n"
"  twist                       measure input twist (5 s)\n"
"  tone mark|space|both [--time S]\n"
"                              test tone at the configured speed, S = 1..15 s (default 15), Ctrl+C stops\n"
"  tone stop\n"
"  loopback [--mode internal|pins] [--count N]  send N test frames without PTT and check them\n"
"  monitor [-o FILE] [--hex] [--all]\n"
"                              print frames from the modem until Ctrl+C\n"
"  bt status                   show BM78 Bluetooth status\n"
"  bt bridge app|eeprom|flash  enter USB-CDC <-> UART bridge for BM78 tools (115200 8N1)\n"
"  flash FILE.bin               write new firmware through the bootloader\n"
"\n"
"  -p PORT      serial port (COM5, /dev/ttyACM0); default: auto-detect\n"
"  -t SECONDS   reply timeout (decimals allowed), overrides every default\n"
"  -v           print every KISS frame in hex on stderr\n"
"  --version    print the version\n"
"  --help       print this text\n", f);
}

static int bad(FILE *err, const char *fmt, const char *arg)
{
    fputs("digmo: ", err);
    fprintf(err, fmt, arg ? arg : "");
    fputc('\n', err);
    cli_print_usage(err);
    return DIGMO_EXIT_USAGE;
}

/* Whole-string integer in [lo, hi]. */
static bool parse_int(const char *s, long lo, long hi, long *v)
{
    char *end;
    if (!s || !*s)
        return false;
    long x = strtol(s, &end, 10);
    if (*end || x < lo || x > hi)
        return false;
    *v = x;
    return true;
}

int cli_parse(int argc, char **argv, cli_t *o, FILE *err)
{
    memset(o, 0, sizeof *o);
    o->cmd = CMD_NONE;
    o->timeout_ms = -1;
    o->tone_time_s = 15;
    o->lb_count = 1;

    int i = 1;
    for (; i < argc && argv[i][0] == '-'; i++) {
        const char *a = argv[i];
        if (!strcmp(a, "--help") || !strcmp(a, "-h")) {
            o->cmd = CMD_HELP;
            return DIGMO_EXIT_OK;
        }
        if (!strcmp(a, "--version")) {
            o->cmd = CMD_VERSION;
            return DIGMO_EXIT_OK;
        }
        if (!strcmp(a, "-v")) {
            o->verbose = true;
        } else if (!strcmp(a, "-p")) {
            if (++i >= argc)
                return bad(err, "-p needs a port name", NULL);
            o->port = argv[i];
        } else if (!strcmp(a, "-t")) {
            if (++i >= argc)
                return bad(err, "-t needs a number of seconds", NULL);
            char *end;
            double s = strtod(argv[i], &end);
            if (!*argv[i] || *end || !isfinite(s) || s <= 0.0 || s > 3600.0)
                return bad(err, "bad timeout '%s' (seconds, 0..3600)", argv[i]);
            o->timeout_ms = (int)(s * 1000.0 + 0.5);
            if (o->timeout_ms < 1)
                o->timeout_ms = 1;
        } else {
            return bad(err, "unknown option '%s'", a);
        }
    }
    if (i >= argc)
        return bad(err, "no command given", NULL);

    const char *c = argv[i++];
    static const struct { const char *name; cli_cmd_t cmd; } simple[] = {
        {"ports", CMD_PORTS}, {"info", CMD_INFO}, {"get", CMD_GET}, {"save", CMD_SAVE},
        {"reset-rx", CMD_RESET_RX}, {"adjust", CMD_ADJUST}, {"twist", CMD_TWIST},
    };
    for (size_t k = 0; k < sizeof simple / sizeof simple[0]; k++) {
        if (!strcmp(c, simple[k].name)) {
            o->cmd = simple[k].cmd;
            if (i < argc)
                return bad(err, "unexpected argument '%s'", argv[i]);
            return DIGMO_EXIT_OK;
        }
    }

    if (!strcmp(c, "set")) {
        o->cmd = CMD_SET;
        if (i >= argc)
            return bad(err, "set needs NAME=VALUE arguments", NULL);
        o->argc = argc - i;
        o->argv = &argv[i];
        return DIGMO_EXIT_OK;
    }

    if (!strcmp(c, "stats")) {
        o->cmd = CMD_STATS;
        for (; i < argc; i++) {
            if (!strcmp(argv[i], "--raw")) {
                o->stats.raw = true;
            } else if (!strcmp(argv[i], "--reset")) {
                o->stats.reset = true;
            } else if (!strcmp(argv[i], "--watch")) {
                long n;
                if (i + 1 >= argc || !parse_int(argv[i + 1], 1, 86400, &n))
                    return bad(err, "--watch needs a number of seconds (1..86400)", NULL);
                o->stats.watch_s = (int)n;
                i++;
            } else {
                return bad(err, "unknown stats argument '%s'", argv[i]);
            }
        }
        if (o->stats.reset && (o->stats.watch_s || o->stats.raw))
            return bad(err, "--reset cannot be combined with --watch or --raw", NULL);
        return DIGMO_EXIT_OK;
    }

    if (!strcmp(c, "level")) {
        o->cmd = CMD_LEVEL;
        for (; i < argc; i++) {
            if (!strcmp(argv[i], "--stream"))
                o->stream = true;
            else
                return bad(err, "unknown level argument '%s'", argv[i]);
        }
        return DIGMO_EXIT_OK;
    }

    if (!strcmp(c, "meter")) {
        o->cmd = CMD_METER;
        o->meter = METER_GET;
        if (i < argc) {
            if (!strcmp(argv[i], "on"))
                o->meter = METER_ON;
            else if (!strcmp(argv[i], "off"))
                o->meter = METER_OFF;
            else
                return bad(err, "meter argument must be on or off (got '%s')", argv[i]);
            i++;
        }
        if (i < argc)
            return bad(err, "unexpected meter argument '%s'", argv[i]);
        return DIGMO_EXIT_OK;
    }

    if (!strcmp(c, "tone")) {
        o->cmd = CMD_TONE;
        if (i >= argc)
            return bad(err, "tone needs mark, space, both or stop", NULL);
        const char *k = argv[i++];
        if (!strcmp(k, "mark"))
            o->tone = TONE_MARK;
        else if (!strcmp(k, "space"))
            o->tone = TONE_SPACE;
        else if (!strcmp(k, "both"))
            o->tone = TONE_BOTH;
        else if (!strcmp(k, "stop"))
            o->tone = TONE_STOP;
        else
            return bad(err, "unknown tone '%s'", k);
        for (; i < argc; i++) {
            if (!strcmp(argv[i], "--time") && o->tone != TONE_STOP) {
                long n;
                if (i + 1 >= argc || !parse_int(argv[i + 1], 1, 15, &n))
                    return bad(err, "--time must be an integer 1..15", NULL);
                o->tone_time_s = (int)n;
                i++;
            } else {
                return bad(err, "unknown tone argument '%s'", argv[i]);
            }
        }
        return DIGMO_EXIT_OK;
    }

    if (!strcmp(c, "loopback")) {
        o->cmd = CMD_LOOPBACK;
        for (; i < argc; i++) {
            if (!strcmp(argv[i], "--mode")) {
                if (i + 1 < argc && !strcmp(argv[i + 1], "internal"))
                    o->lb_mode = 0;
                else if (i + 1 < argc && !strcmp(argv[i + 1], "pins"))
                    o->lb_mode = 1;
                else
                    return bad(err, "--mode must be internal or pins", NULL);
                i++;
            } else if (!strcmp(argv[i], "--count")) {
                long n;
                if (i + 1 >= argc || !parse_int(argv[i + 1], 1, 255, &n))
                    return bad(err, "--count must be an integer 1..255", NULL);
                o->lb_count = (int)n;
                i++;
            } else {
                return bad(err, "unknown loopback argument '%s'", argv[i]);
            }
        }
        return DIGMO_EXIT_OK;
    }

    if (!strcmp(c, "bt")) {
        o->cmd = CMD_BT;
        if (i >= argc || !strcmp(argv[i], "status")) {
            o->bt_bridge = false;
            if (i < argc)
                i++;
            if (i < argc)
                return bad(err, "unexpected argument '%s'", argv[i]);
            return DIGMO_EXIT_OK;
        }
        if (!strcmp(argv[i], "bridge")) {
            o->bt_bridge = true;
            if (++i >= argc)
                return bad(err, "bt bridge needs app, eeprom or flash", NULL);
            if (!strcmp(argv[i], "app"))
                o->bt_mode = 1;
            else if (!strcmp(argv[i], "eeprom"))
                o->bt_mode = 2;
            else if (!strcmp(argv[i], "flash"))
                o->bt_mode = 3;
            else
                return bad(err, "unknown bt bridge mode '%s' (expected app, eeprom or flash)", argv[i]);
            if (++i < argc)
                return bad(err, "unexpected argument '%s'", argv[i]);
            return DIGMO_EXIT_OK;
        }
        return bad(err, "unknown bt subcommand '%s' (expected status or bridge)", argv[i]);
    }

    if (!strcmp(c, "flash")) {
        o->cmd = CMD_FLASH;
        if (i >= argc)
            return bad(err, "flash needs a firmware file (.bin)", NULL);
        o->flash_path = argv[i++];
        if (i < argc)
            return bad(err, "unexpected argument '%s'", argv[i]);
        return DIGMO_EXIT_OK;
    }

    if (!strcmp(c, "monitor")) {
        o->cmd = CMD_MONITOR;
        for (; i < argc; i++) {
            if (!strcmp(argv[i], "-o")) {
                if (i + 1 >= argc)
                    return bad(err, "-o needs a file name", NULL);
                o->log_path = argv[++i];
            } else if (!strcmp(argv[i], "--hex")) {
                o->hex = true;
            } else if (!strcmp(argv[i], "--all")) {
                o->all = true;
            } else {
                return bad(err, "unknown monitor argument '%s'", argv[i]);
            }
        }
        return DIGMO_EXIT_OK;
    }

    return bad(err, "unknown command '%s'", c);
}
