#include <string.h>

#include "cli.h"
#include "digmo.h"
#include "test_util.h"

static int parse(cli_t *o, char *err, size_t errsz, int argc, char **argv)
{
    FILE *f = tmpfile();
    int rc = cli_parse(argc, argv, o, f);
    rewind(f);
    size_t r = fread(err, 1, errsz - 1, f);
    err[r] = 0;
    fclose(f);
    return rc;
}
#define P(...) \
    char *av[] = {"digmo", __VA_ARGS__}; \
    cli_t o; char e[2048]; \
    int rc = parse(&o, e, sizeof e, (int)(sizeof av / sizeof av[0]), av)

int main(void)
{
    { P("-p", "COM5", "info"); CHECK(rc == 0 && o.cmd == CMD_INFO && !strcmp(o.port, "COM5")); CHECK(o.timeout_ms == -1); }
    { P("info"); CHECK(rc == 0 && o.port == NULL && !o.verbose); }
    { P("-t", "0.5", "get"); CHECK(rc == 0 && o.cmd == CMD_GET && o.timeout_ms == 500); }
    { P("-t", "0", "get"); CHECK(rc == 1); }
    { P("-t", "abc", "get"); CHECK(rc == 1); }
    { P("-v", "ports"); CHECK(rc == 0 && o.cmd == CMD_PORTS && o.verbose); }
    { P("set", "a=1", "b=2"); CHECK(rc == 0 && o.cmd == CMD_SET && o.argc == 2 && !strcmp(o.argv[1], "b=2")); }
    { P("set"); CHECK(rc == 1); }
    { P("stats", "--watch", "2", "--raw"); CHECK(rc == 0 && o.cmd == CMD_STATS && o.stats.watch_s == 2 && o.stats.raw && !o.stats.reset); }
    { P("stats", "--reset"); CHECK(rc == 0 && o.stats.reset); }
    { P("stats", "--watch", "0"); CHECK(rc == 1); }
    { P("stats", "--watch"); CHECK(rc == 1); }
    { P("stats", "--reset", "--watch", "1"); CHECK(rc == 1); }
    { P("tone", "mark", "--time", "15"); CHECK(rc == 0 && o.cmd == CMD_TONE && o.tone == TONE_MARK && o.tone_time_s == 15); }
    { P("tone", "both"); CHECK(rc == 0 && o.tone == TONE_BOTH && o.tone_time_s == 15); }
    { P("tone", "space", "--time", "1"); CHECK(rc == 0 && o.tone == TONE_SPACE && o.tone_time_s == 1); }
    { P("tone", "mark", "--time", "16"); CHECK(rc == 1); CHECK(strstr(e, "usage") != NULL); }
    { P("tone", "mark", "--time", "0"); CHECK(rc == 1); }
    { P("tone", "mark", "--time", "-3"); CHECK(rc == 1); }
    { P("tone", "mark", "--time", "x"); CHECK(rc == 1); }
    { P("tone", "mark", "--time", "2.5"); CHECK(rc == 1); }
    { P("tone", "mark", "--port", "1"); CHECK(rc == 1); }
    { P("tone", "mark", "--port", "0"); CHECK(rc == 1); }
    { P("tone"); CHECK(rc == 1); }
    { P("tone", "stop"); CHECK(rc == 0 && o.tone == TONE_STOP); }
    { P("tone", "stop", "--port", "1"); CHECK(rc == 1); }
    { P("tone", "loud"); CHECK(rc == 1); }
    { P("monitor", "-o", "x.log", "--hex", "--all");
      CHECK(rc == 0 && o.cmd == CMD_MONITOR && !strcmp(o.log_path, "x.log") && o.hex && o.all); }
    { P("loopback"); CHECK(rc == 0 && o.cmd == CMD_LOOPBACK && o.lb_mode == 0 && o.lb_count == 1); }
    { P("loopback", "--mode", "pins", "--count", "10"); CHECK(rc == 0 && o.lb_mode == 1 && o.lb_count == 10); }
    { P("loopback", "--mode", "internal", "--count", "255"); CHECK(rc == 0 && o.lb_mode == 0 && o.lb_count == 255); }
    { P("loopback", "--count", "0"); CHECK(rc == 1); }
    { P("loopback", "--count", "256"); CHECK(rc == 1); }
    { P("loopback", "--mode", "foo"); CHECK(rc == 1); }
    { P("loopback", "--mode"); CHECK(rc == 1); }
    { P("loopback", "--port", "1"); CHECK(rc == 1); }
    { P("flash", "fw.bin"); CHECK(rc == 0 && o.cmd == CMD_FLASH && !strcmp(o.flash_path, "fw.bin")); }
    { P("-p", "COM5", "flash", "fw.bin"); CHECK(rc == 0 && o.cmd == CMD_FLASH && !strcmp(o.port, "COM5")); }
    { P("flash"); CHECK(rc == 1); }
    { P("flash", "a.bin", "b.bin"); CHECK(rc == 1); }
    { P("monitor"); CHECK(rc == 0 && o.log_path == NULL && !o.hex && !o.all); }
    { P("monitor", "--port", "1"); CHECK(rc == 1); }
    { P("level", "--stream"); CHECK(rc == 0 && o.cmd == CMD_LEVEL && o.stream); }
    { P("level"); CHECK(rc == 0 && !o.stream); }
    { P("meter"); CHECK(rc == 0 && o.cmd == CMD_METER && o.meter == METER_GET); }
    { P("meter", "on"); CHECK(rc == 0 && o.cmd == CMD_METER && o.meter == METER_ON); }
    { P("meter", "off"); CHECK(rc == 0 && o.cmd == CMD_METER && o.meter == METER_OFF); }
    { P("meter", "foo"); CHECK(rc == 1); }
    { P("meter", "on", "extra"); CHECK(rc == 1); }
    { P("adjust"); CHECK(rc == 0 && o.cmd == CMD_ADJUST); }
    { P("twist"); CHECK(rc == 0 && o.cmd == CMD_TWIST); }
    { P("save"); CHECK(rc == 0 && o.cmd == CMD_SAVE); }
    { P("reset-rx"); CHECK(rc == 0 && o.cmd == CMD_RESET_RX); }
    { P("get", "extra"); CHECK(rc == 1); }
    { P("frobnicate"); CHECK(rc == 1); CHECK(strstr(e, "frobnicate") != NULL); }
    { P("--bogus", "info"); CHECK(rc == 1); }
    { P("-p"); CHECK(rc == 1); }
    { char *av[] = {"digmo"}; cli_t o; char e[2048]; int rc = parse(&o, e, sizeof e, 1, av); CHECK(rc == 1 && o.cmd == CMD_NONE); }
    { P("--version"); CHECK(rc == 0 && o.cmd == CMD_VERSION); }
    { P("--help"); CHECK(rc == 0 && o.cmd == CMD_HELP); }

    if (g_failures) {
        printf("%d failure(s)\n", g_failures);
        return 1;
    }
    printf("test_cli: ok\n");
    return 0;
}
