/* End-to-end: digmo_main against a scripted peer on a pty. The peer answers the identity
   requests (29 hardware, 28 firmware) and then stays silent, so `get` must time out. */
#define _DEFAULT_SOURCE
#define _DARWIN_C_SOURCE
#include <errno.h>
#include <sys/select.h>
#ifdef __APPLE__
#include <util.h>
#else
#include <pty.h>
#endif
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "app.h"
#include "digmo.h"
#include "kiss.h"
#include "kiss_hw.h"
#include "test_util.h"

static void reply_string(int master, uint8_t sub, const char *s)
{
    uint8_t data[64], buf[KISS_ENC_MAX];
    size_t n = strlen(s);
    data[0] = sub;
    memcpy(data + 1, s, n);
    size_t len = kiss_encode_cmd(KISS_CMD_SETHW, data, n + 1, buf, sizeof buf);
    if (write(master, buf, len) != (ssize_t)len)
        g_failures++;
}

/* Run digmo_main(argv) in a child; the peer on the pty master answers identity requests only.
   Returns the child's exit code; its stderr goes to err (NUL-terminated). */
static int run_digmo(char **argv, int argc, char *err, size_t errmax)
{
    int master, slave;
    char name[128];
    int ep[2];
    CHECK(openpty(&master, &slave, name, NULL, NULL) == 0);
    CHECK(pipe(ep) == 0);
    argv[2] = name; /* the slot after -p */
    pid_t pid = fork();
    if (pid == 0) {
        dup2(ep[1], 2);
        close(ep[0]);
        close(ep[1]);
        close(master);
        close(slave);
        _exit(digmo_main(argc, argv));
    }
    close(ep[1]); /* the parent keeps `slave` open, so the master never reports a hang-up early */

    uint8_t acc[256];
    size_t used = 0;
    size_t elen = 0;
    bool master_open = true;
    int status = 0;
    time_t t0 = time(NULL);
    while (time(NULL) - t0 < 10) {
        /* select() rather than poll(): macOS poll() does not support character devices. */
        fd_set rd;
        FD_ZERO(&rd);
        if (master_open)
            FD_SET(master, &rd);
        FD_SET(ep[0], &rd);
        int nfds = (master > ep[0] ? master : ep[0]) + 1;
        struct timeval tv = {0, 50000};
        if (select(nfds, &rd, NULL, NULL, &tv) > 0) {
            if (master_open && FD_ISSET(master, &rd)) {
                long n = read(master, acc + used, sizeof acc - used);
                if (n > 0)
                    used += (size_t)n;
                else
                    master_open = false;
                /* complete frames: C0 06 <sub> C0 */
                size_t k = 0;
                while (k + 3 < used) {
                    if (acc[k] == 0xC0 && acc[k + 1] == 0x06 && acc[k + 3] == 0xC0) {
                        if (acc[k + 2] == KISS_HW_GET_HARDWARE_VERSION)
                            reply_string(master, acc[k + 2], "DIGMO.TNC.V.1.0");
                        else if (acc[k + 2] == KISS_HW_GET_FIRMWARE_VERSION)
                            reply_string(master, acc[k + 2], KISS_HW_FW_VERSION);
                        k += 4;
                    } else {
                        k++;
                    }
                }
                memmove(acc, acc + k, used - k);
                used -= k;
            }
            if (FD_ISSET(ep[0], &rd)) {
                long n = read(ep[0], err + elen, errmax - 1 - elen);
                if (n > 0)
                    elen += (size_t)n;
            }
        }
        if (waitpid(pid, &status, WNOHANG) == pid) {
            pid = 0;
            break;
        }
    }
    if (pid != 0) {
        kill(pid, SIGKILL);
        waitpid(pid, &status, 0);
        CHECK(!"digmo did not finish in time");
    }
    for (;;) { /* what is left in the pipe */
        long n = read(ep[0], err + elen, errmax - 1 - elen);
        if (n <= 0)
            break;
        elen += (size_t)n;
    }
    err[elen] = '\0';
    close(ep[0]);
    close(master);
    close(slave);
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

static void test_get_timeout_is_reported(void)
{
    char err[1024] = "";
    char *argv[] = {"digmo", "-p", "", "-t", "0.3", "get", NULL};
    int rc = run_digmo(argv, 6, err, sizeof err);
    CHECK(rc == DIGMO_EXIT_TIMEOUT);
    CHECK(strstr(err, "digmo: no reply from the modem (timeout)") != NULL);
    if (g_failures)
        printf("stderr was: %s\n", err);
}

int main(void)
{
    test_get_timeout_is_reported();
    if (g_failures)
        printf("%d check(s) failed\n", g_failures);
    return g_failures ? 1 : 0;
}
