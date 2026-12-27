#define _DEFAULT_SOURCE
#define _DARWIN_C_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <sys/select.h>
#ifdef __APPLE__
#include <util.h>
#else
#include <pty.h>
#endif
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "interrupt.h"
#include "link.h"
#include "platform.h"
#ifdef __linux__
#include "posix_ports.h"
#endif
#include "test_util.h"

static int master, slave_fd;
static char slave_name[128];

static int open_pty(void)
{
    return openpty(&master, &slave_fd, slave_name, NULL, NULL);
}

/* select() rather than poll(): macOS poll() does not support character devices. */
static int readable(int fd, int ms)
{
    fd_set set;
    FD_ZERO(&set);
    FD_SET(fd, &set);
    struct timeval tv = {ms / 1000, (ms % 1000) * 1000};
    return select(fd + 1, &set, NULL, NULL, &tv);
}

static long master_read(uint8_t *buf, size_t max)
{
    if (readable(master, 1000) <= 0)
        return 0;
    return read(master, buf, max);
}

static void test_serial_roundtrip(void)
{
    CHECK(open_pty() == 0);
    char err[128];
    transport_t *t = plat_serial_open(slave_name, err, sizeof err);
    CHECK(t != NULL);
    if (!t)
        return;
    link_t l;
    link_init(&l, t, NULL);
    const uint8_t req[] = {0x0D};
    const uint8_t reply[] = {0xC0, 0x06, 0x0D, 0x00, 0x02, 0xC0};
    CHECK(write(master, reply, sizeof reply) == (ssize_t)sizeof reply);
    link_frame_t f;
    int rc = link_request(&l, 0, req, 1, 0x0D, -1, &f, 1000);
    CHECK(rc == LINK_OK);
    CHECK(f.len == 3 && f.data[0] == 0x0D && f.data[1] == 0x00 && f.data[2] == 0x02);
    uint8_t buf[16];
    long n = master_read(buf, sizeof buf);
    const uint8_t want[] = {0xC0, 0x06, 0x0D, 0xC0};
    CHECK(n == 4 && memcmp(buf, want, 4) == 0);
    t->close(t);
    close(master);
    close(slave_fd);
}

static void test_serial_raw_mode(void)
{
    CHECK(open_pty() == 0);
    char err[128];
    transport_t *t = plat_serial_open(slave_name, err, sizeof err);
    CHECK(t != NULL);
    if (!t)
        return;
    const uint8_t in[] = {0x0A, 0x0D, 0x03};
    CHECK(write(master, in, sizeof in) == (ssize_t)sizeof in);
    uint8_t buf[8];
    long n = t->read(t, buf, sizeof buf, 1000);
    CHECK(n == 3 && memcmp(buf, in, 3) == 0);
    uint8_t out[] = {0x0A, 0x0D};
    CHECK(t->write(t, out, sizeof out) == 0);
    n = master_read(buf, sizeof buf);
    CHECK(n == 2 && buf[0] == 0x0A && buf[1] == 0x0D);
    /* nothing echoed back to the master */
    CHECK(readable(master, 100) == 0);
    CHECK(t->read(t, buf, sizeof buf, 50) == 0); /* timeout */
    t->close(t);
    close(master);
    close(slave_fd);
}

static void test_serial_hangup(void)
{
    CHECK(open_pty() == 0);
    char err[128];
    transport_t *t = plat_serial_open(slave_name, err, sizeof err);
    CHECK(t != NULL);
    if (!t)
        return;
    close(master);
    uint8_t buf[8];
    CHECK(t->read(t, buf, sizeof buf, 500) == -1);
    link_t l;
    link_init(&l, t, NULL);
    const uint8_t req[] = {0x0D};
    link_frame_t f;
    CHECK(link_request(&l, 0, req, 1, 0x0D, -1, &f, 500) == LINK_IO);
    t->close(t);
    close(slave_fd);
}

static void test_serial_interrupt(void)
{
    CHECK(open_pty() == 0);
    char err[128];
    transport_t *t = plat_serial_open(slave_name, err, sizeof err);
    CHECK(t != NULL);
    if (!t)
        return;
    plat_install_interrupt();
    digmo_interrupted = 0;
    uint64_t t0 = t->now_ms(t);
    raise(SIGINT);
    uint8_t buf[8];
    CHECK(t->read(t, buf, sizeof buf, 5000) == 0);
    CHECK(digmo_interrupted == 1);
    CHECK(t->now_ms(t) - t0 < 1000);
    digmo_interrupted = 0;
    t->close(t);
    close(master);
    close(slave_fd);
}

#ifdef __linux__ /* sysfs discovery is Linux-only */
static void mk(const char *root, const char *name, const char *vid, const char *pid,
               const char *prod)
{
    char p[512];
    snprintf(p, sizeof p, "%s/%s", root, name);
    mkdir(p, 0755);
    snprintf(p, sizeof p, "%s/%s/device", root, name);
    mkdir(p, 0755);
    const char *files[3] = {"idVendor", "idProduct", "product"};
    const char *vals[3] = {vid, pid, prod};
    for (int i = 0; i < 3; i++) {
        snprintf(p, sizeof p, "%s/%s/%s", root, name, files[i]);
        FILE *f = fopen(p, "w");
        if (f) {
            fprintf(f, "%s\n", vals[i]);
            fclose(f);
        }
    }
}

static void test_list_ports(void)
{
    char root[] = "/tmp/digmo_sysfs_XXXXXX";
    CHECK(mkdtemp(root) != NULL);
    mk(root, "ttyACM0", "0483", "5740", "DIGMO.TNC");
    mk(root, "ttyACM1", "1234", "5678", "Other");
    plat_port_t ports[8];
    size_t n = posix_list_ports_in(root, ports, 8);
    CHECK(n == 1);
    if (n == 1) {
        CHECK(strcmp(ports[0].path, "/dev/ttyACM0") == 0);
        CHECK(strcmp(ports[0].desc, "DIGMO.TNC") == 0);
    }
    /* numeric sort and non-ACM names */
    mk(root, "ttyACM10", "0483", "5740", "DIGMO.TNC");
    mk(root, "ttyACM2", "0483", "5740", "DIGMO.TNC");
    mk(root, "ttyS0", "0483", "5740", "NotACM");
    n = posix_list_ports_in(root, ports, 8);
    CHECK(n == 3);
    if (n == 3) {
        CHECK(strcmp(ports[0].path, "/dev/ttyACM0") == 0);
        CHECK(strcmp(ports[1].path, "/dev/ttyACM2") == 0);
        CHECK(strcmp(ports[2].path, "/dev/ttyACM10") == 0);
    }
    CHECK(posix_list_ports_in(root, ports, 1) == 1);
    CHECK(posix_list_ports_in("/nonexistent_root", ports, 8) == 0);
    char cmd[256];
    snprintf(cmd, sizeof cmd, "rm -rf %s", root);
    CHECK(system(cmd) == 0);
}
#endif

static void test_open_missing(void)
{
    char err[128] = "";
    CHECK(plat_serial_open("/dev/nonexistent", err, sizeof err) == NULL);
    CHECK(strstr(err, "/dev/nonexistent") != NULL);
}

static void test_time(void)
{
    char ts[13], dt[20];
    plat_timestamp(ts);
    plat_datetime(dt);
    CHECK(strlen(ts) == 12 && ts[2] == ':' && ts[5] == ':' && ts[8] == '.');
    CHECK(strlen(dt) == 19 && dt[4] == '-' && dt[10] == ' ' && dt[13] == ':');
}

int main(void)
{
    test_serial_roundtrip();
    test_serial_raw_mode();
    test_serial_hangup();
    test_serial_interrupt();
#ifdef __linux__
    test_list_ports();
#endif
    test_open_missing();
    test_time();
    if (g_failures)
        printf("%d check(s) failed\n", g_failures);
    return g_failures ? 1 : 0;
}
