#include "app.h"

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "boot_link.h"
#include "cli.h"
#include "cmd.h"
#include "cmd_audio.h"
#include "cmd_flash.h"
#include "cmd_loopback.h"
#include "cmd_monitor.h"
#include "cmd_settings.h"
#include "cmd_stats.h"
#include "device.h"
#include "digmo.h"
#include "interrupt.h"
#include "kiss_hw.h"
#include "link.h"
#include "platform.h"

#define MAX_PORTS 16
#define PROBE_TIMEOUT_MS 500

typedef struct {
    transport_t *t;
    link_t link;
    device_info_t dev;
    char name[96];
    char open_err[160]; /* why the port could not be opened; empty if it was opened */
} session_t;

static void ctx_init(cmd_ctx_t *c, int timeout_ms)
{
    c->timeout_ms = DIGMO_TIMEOUT_MS;
    c->save_timeout_ms = DIGMO_SAVE_TIMEOUT_MS;
    c->adjust_timeout_ms = DIGMO_ADJUST_TIMEOUT_MS;
    c->twist_timeout_ms = DIGMO_TWIST_TIMEOUT_MS;
    c->loopback_timeout_ms = 0;
    if (timeout_ms >= 0) {
        c->timeout_ms = c->save_timeout_ms = c->adjust_timeout_ms = c->twist_timeout_ms =
            c->loopback_timeout_ms = timeout_ms;
    }
}

/* Open path and check that a DIGMO.TNC answers. On DIGMO_EXIT_OK the port stays open in s.
   Messages (when err != NULL) go to err. */
static int probe(session_t *s, const char *path, const cli_t *o, int timeout_ms, FILE *err)
{
    memset(s, 0, sizeof *s);
    s->t = plat_serial_open(path, s->open_err, sizeof s->open_err);
    if (!s->t) {
        if (err) /* the platform message already names the port */
            fprintf(err, "digmo: %s\n", s->open_err);
        return DIGMO_EXIT_PORT;
    }
    snprintf(s->name, sizeof s->name, "%s", path);
    link_init(&s->link, s->t, o->verbose ? stderr : NULL);
    int rc = device_check(&s->link, &s->dev, timeout_ms, err, path);
    if (rc == DIGMO_EXIT_PORT && err)
        fputs("digmo: lost the port (I/O error)\n", err);
    if (rc != DIGMO_EXIT_OK) {
        s->t->close(s->t);
        s->t = NULL;
    }
    return rc;
}

static int list_ports(const cli_t *o)
{
    plat_port_t ports[MAX_PORTS];
    size_t n = plat_list_ports(ports, MAX_PORTS);
    if (n == 0) {
        puts("no candidate ports (VID 0483 / PID 5740)");
        return DIGMO_EXIT_OK;
    }
    int timeout = o->timeout_ms >= 0 ? o->timeout_ms : PROBE_TIMEOUT_MS;
    for (size_t i = 0; i < n; i++) {
        /* The bootloader first: it ignores KISS, and the modem ignores a HELLO frame. */
        char err[160];
        transport_t *t = plat_serial_open(ports[i].path, err, sizeof err);
        if (t != NULL) {
            boot_hello_t h;
            int st = boot_hello(t, &h, FLASH_HELLO_TIMEOUT_MS);
            t->close(t);
            if (st == LINK_OK) {
                printf("%s  %s  DIGMO.TNC bootloader %s\n", ports[i].path, ports[i].desc,
                       h.version);
                continue;
            }
            if (st == LINK_INTR)
                return DIGMO_EXIT_TIMEOUT;
        }
        session_t s;
        int rc = probe(&s, ports[i].path, o, timeout, NULL);
        if (rc == DIGMO_EXIT_OK) {
            printf("%s  %s  DIGMO.TNC %s\n", ports[i].path, ports[i].desc, s.dev.fw);
            s.t->close(s.t);
        } else {
            printf("%s  %s  %s\n", ports[i].path, ports[i].desc,
                   s.open_err[0] ? "cannot open (in use?)" : "not answering");
        }
    }
    return DIGMO_EXIT_OK;
}

static int open_session(session_t *s, const cli_t *o)
{
    if (o->port) {
        int timeout = o->timeout_ms >= 0 ? o->timeout_ms : DIGMO_TIMEOUT_MS;
        int rc = probe(s, o->port, o, timeout, stderr);
        if (rc == DIGMO_EXIT_TIMEOUT)
            fprintf(stderr, "digmo: no reply from %s\n", o->port);
        return rc;
    }

    int timeout = o->timeout_ms >= 0 ? o->timeout_ms : PROBE_TIMEOUT_MS;
    plat_port_t ports[MAX_PORTS];
    size_t n = plat_list_ports(ports, MAX_PORTS);
    bool ok[MAX_PORTS] = { false };
    char failed[MAX_PORTS][160];
    memset(failed, 0, sizeof failed);
    size_t found = 0;
    for (size_t i = 0; i < n; i++) {
        session_t cand;
        /* The first one stays open in s (a link must not be copied); later ones are probed in cand. */
        session_t *dst = found == 0 ? s : &cand;
        if (probe(dst, ports[i].path, o, timeout, NULL) != DIGMO_EXIT_OK) {
            snprintf(failed[i], sizeof failed[i], "%s", dst->open_err);
            continue;
        }
        ok[i] = true;
        if (++found > 1)
            cand.t->close(cand.t);
    }
    if (found == 0) {
        fputs("digmo: no DIGMO.TNC found; use -p\n", stderr);
        for (size_t i = 0; i < n; i++) {
            if (failed[i][0])
                fprintf(stderr, "  %s\n", failed[i]);
        }
        return DIGMO_EXIT_PORT;
    }
    if (found > 1) {
        s->t->close(s->t);
        s->t = NULL;
        fputs("digmo: several DIGMO.TNC found; use -p to choose one:\n", stderr);
        for (size_t i = 0; i < n; i++) {
            if (ok[i])
                fprintf(stderr, "  %s  %s\n", ports[i].path, ports[i].desc);
        }
        return DIGMO_EXIT_PORT;
    }
    /* Candidates were probed quietly; the winner's mismatch is reported once, like device_check does. */
    if (strcmp(s->dev.fw, KISS_HW_FW_VERSION) != 0)
        fprintf(stderr, "warning: modem firmware %s, digmo was built for firmware %s\n", s->dev.fw,
                KISS_HW_FW_VERSION);
    return DIGMO_EXIT_OK;
}

static int run_command(session_t *s, const cli_t *o)
{
    cmd_ctx_t c;
    ctx_init(&c, o->timeout_ms);
    link_t *l = &s->link;
    switch (o->cmd) {
    case CMD_INFO: return cmd_info(l, &c, stdout);
    case CMD_GET: return cmd_get(l, &c, stdout, o->verbose);
    case CMD_SET: return cmd_set(l, &c, stdout, o->argc, o->argv);
    case CMD_SAVE: return cmd_save(l, &c, stdout);
    case CMD_RESET_RX: return cmd_reset_rx(l, &c, stdout);
    case CMD_STATS: {
        stats_opts_t so = o->stats;
        so.clear_screen = so.watch_s > 0 && plat_isatty(stdout);
        if (so.clear_screen)
            plat_enable_ansi();
        return cmd_stats(l, &c, stdout, &so);
    }
    case CMD_LEVEL: return cmd_level(l, &c, stdout, o->stream);
    case CMD_METER: return cmd_meter(l, &c, stdout, stderr, o->meter);
    case CMD_ADJUST: return cmd_adjust(l, &c, stdout);
    case CMD_TWIST: return cmd_twist(l, &c, stdout);
    case CMD_TONE:
        return cmd_tone(l, &c, stdout, o->tone, o->tone_time_s);
    case CMD_LOOPBACK:
        return cmd_loopback(l, &c, stdout, (uint8_t)o->lb_mode, (uint8_t)o->lb_count);
    case CMD_BT:
        return cmd_bt(l, &c, stdout, o->bt_bridge, (uint8_t)o->bt_mode);
    default: return DIGMO_EXIT_USAGE;
    }
}

/* ---- flash ---- */

typedef struct {
    const char *fixed; /* -p PORT */
    char path[96];     /* the auto-detected port; the bootloader keeps the same name */
} flash_ctx_t;

static transport_t *flash_open(void *ctx, char *err, size_t errlen)
{
    flash_ctx_t *fc = ctx;
    if (fc->fixed)
        return plat_serial_open(fc->fixed, err, errlen);
    transport_t *t = plat_serial_open(fc->path, err, errlen);
    if (t)
        return t;
    /* The name changed on re-enumeration (Linux, macOS): take the only candidate. */
    plat_port_t ports[MAX_PORTS];
    size_t n = plat_list_ports(ports, MAX_PORTS);
    if (n != 1)
        return NULL;
    t = plat_serial_open(ports[0].path, err, errlen);
    if (t)
        snprintf(fc->path, sizeof fc->path, "%s", ports[0].path);
    return t;
}

static void flash_sleep(void *ctx, int ms)
{
    (void)ctx;
    plat_sleep_ms(ms);
}

static int run_flash(const cli_t *o)
{
    uint8_t *img;
    uint32_t len;
    int rc = cmd_flash_file(o->flash_path, &img, &len, stderr);
    if (rc != DIGMO_EXIT_OK)
        return rc; /* no port touched */

    flash_ctx_t fc;
    memset(&fc, 0, sizeof fc);
    fc.fixed = o->port;
    if (!o->port) {
        plat_port_t ports[MAX_PORTS];
        size_t n = plat_list_ports(ports, MAX_PORTS);
        if (n != 1) {
            fputs(n == 0 ? "digmo: no candidate ports (VID 0483 / PID 5740); use -p\n"
                         : "digmo: several candidate ports; use -p to choose one:\n",
                  stderr);
            for (size_t i = 0; n > 1 && i < n; i++)
                fprintf(stderr, "  %s  %s\n", ports[i].path, ports[i].desc);
            free(img);
            return DIGMO_EXIT_PORT;
        }
        snprintf(fc.path, sizeof fc.path, "%s", ports[0].path);
    }

    cmd_ctx_t c;
    ctx_init(&c, o->timeout_ms);
    flash_port_t p = {flash_open, flash_sleep, &fc, plat_isatty(stdout)};
    plat_install_interrupt();
    printf("flashing %s (%u bytes) on %s\n", o->flash_path, (unsigned)len,
           o->port ? o->port : fc.path);
    rc = cmd_flash(&p, img, len, &c, stdout, stderr);
    free(img);
    return rc;
}

/* Exit 2 / 3 that no command explained (and that is not Ctrl+C): say what happened. */
static void report_failure(int rc, const link_t *l)
{
    if (l->explained || digmo_interrupted)
        return;
    if (rc == DIGMO_EXIT_TIMEOUT)
        fputs("digmo: no reply from the modem (timeout)\n", stderr);
    else if (rc == DIGMO_EXIT_PORT)
        fputs("digmo: lost the port (I/O error)\n", stderr);
}

int digmo_main(int argc, char **argv)
{
    cli_t o;
    int rc = cli_parse(argc, argv, &o, stderr);
    if (rc != DIGMO_EXIT_OK)
        return rc;
    if (o.cmd == CMD_HELP) {
        cli_print_usage(stdout);
        return DIGMO_EXIT_OK;
    }
    if (o.cmd == CMD_VERSION) {
        printf("digmo %s (built for firmware %s)\n", DIGMO_VERSION, KISS_HW_FW_VERSION);
        return DIGMO_EXIT_OK;
    }

    if (o.cmd == CMD_FLASH)
        return run_flash(&o);

    plat_install_interrupt();
    if (o.cmd == CMD_PORTS)
        return list_ports(&o);

    FILE *log = NULL;
    if (o.cmd == CMD_MONITOR && o.log_path) {
        log = fopen(o.log_path, "a");
        if (!log) {
            fprintf(stderr, "digmo: cannot open %s for writing\n", o.log_path);
            return DIGMO_EXIT_FILE;
        }
    }

    session_t s;
    rc = open_session(&s, &o);
    if (rc != DIGMO_EXIT_OK) {
        if (log)
            fclose(log);
        return rc;
    }

    if (o.cmd == CMD_MONITOR) {
        monitor_opts_t mo;
        memset(&mo, 0, sizeof mo);
        mo.log = log;
        mo.hex = o.hex;
        mo.all = o.all;
        mo.port_name = s.name;
        mo.dev = &s.dev;
        mo.timestamp = plat_timestamp;
        mo.datetime = plat_datetime;
        rc = cmd_monitor(&s.link, stdout, &mo);
    } else {
        rc = run_command(&s, &o);
    }

    if (o.verbose)
        fprintf(stderr, "digmo: %u data frames skipped while waiting for replies\n",
                (unsigned)link_skipped_data(&s.link));
    s.t->close(s.t);
    if (log)
        fclose(log);
    report_failure(rc, &s.link);
    return rc;
}
