#include <stdio.h>
#include <string.h>

#include "port_pick.h"
#include "test_util.h"

static port_cand_t cand(const char *path, unsigned vid, unsigned pid, const char *desc)
{
    port_cand_t c;
    memset(&c, 0, sizeof c);
    snprintf(c.path, sizeof c.path, "%s", path);
    snprintf(c.desc, sizeof c.desc, "%s", desc);
    c.vid = vid;
    c.pid = pid;
    return c;
}

static void test_port_pick_filters(void)
{
    port_cand_t c[3] = {
        cand("/dev/cu.usbmodem2101", 0x0483, 0x5740, "DIGMO.TNC"),
        cand("/dev/cu.usbmodem1101", 0x2341, 0x0043, "Arduino Uno"),
        cand("/dev/cu.usbserial-1", 0x0483, 0x374b, "STLink"),
    };
    plat_port_t out[8];
    size_t n = port_pick(c, 3, out, 8);
    CHECK(n == 1);
    if (n == 1) {
        CHECK(strcmp(out[0].path, "/dev/cu.usbmodem2101") == 0);
        CHECK(strcmp(out[0].desc, "DIGMO.TNC") == 0);
    }
}

static void test_port_pick_sorted(void)
{
    port_cand_t c[2] = {
        cand("/dev/cu.usbmodem3101", 0x0483, 0x5740, "DIGMO.TNC"),
        cand("/dev/cu.usbmodem1201", 0x0483, 0x5740, "DIGMO.TNC"),
    };
    plat_port_t out[8];
    CHECK(port_pick(c, 2, out, 8) == 2);
    CHECK(strcmp(out[0].path, "/dev/cu.usbmodem1201") == 0);
    CHECK(strcmp(out[1].path, "/dev/cu.usbmodem3101") == 0);
}

static void test_port_pick_max(void)
{
    port_cand_t c[3] = {
        cand("/dev/cu.usbmodem3", 0x0483, 0x5740, "DIGMO.TNC"),
        cand("/dev/cu.usbmodem1", 0x0483, 0x5740, "DIGMO.TNC"),
        cand("/dev/cu.usbmodem2", 0x0483, 0x5740, "DIGMO.TNC"),
    };
    plat_port_t out[2];
    CHECK(port_pick(c, 3, out, 2) == 2);
    CHECK(strcmp(out[0].path, "/dev/cu.usbmodem1") == 0);
    CHECK(strcmp(out[1].path, "/dev/cu.usbmodem2") == 0);
}

static void test_port_pick_empty(void)
{
    plat_port_t out[2];
    CHECK(port_pick(NULL, 0, out, 2) == 0);
}

int main(void)
{
    test_port_pick_filters();
    test_port_pick_sorted();
    test_port_pick_max();
    test_port_pick_empty();
    if (g_failures)
        printf("%d check(s) failed\n", g_failures);
    return g_failures ? 1 : 0;
}
