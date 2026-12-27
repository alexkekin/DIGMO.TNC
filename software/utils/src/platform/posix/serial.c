/* POSIX serial port transport: raw 115200 8N1, exclusive, select()-based waits.
   select() rather than poll(): macOS poll() does not support character devices. */
#define _DEFAULT_SOURCE
#define _DARWIN_C_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <sys/select.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

#include "interrupt.h"
#include "platform.h"

typedef struct {
    transport_t t; /* first member */
    int fd;
} serial_t;

static uint64_t mono_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;
}

/* Waits until fd is readable (or writable); >0 ready, 0 timeout, -1 error (errno set). */
static int wait_fd(int fd, int for_write, int timeout_ms)
{
    if (fd < 0 || fd >= FD_SETSIZE) {
        errno = EBADF;
        return -1;
    }
    fd_set set;
    FD_ZERO(&set);
    FD_SET(fd, &set);
    struct timeval tv = {timeout_ms / 1000, (timeout_ms % 1000) * 1000};
    return select(fd + 1, for_write ? NULL : &set, for_write ? &set : NULL, NULL, &tv);
}

static uint64_t serial_now_ms(transport_t *t)
{
    (void)t;
    return mono_ms();
}

static int serial_write(transport_t *t, const uint8_t *buf, size_t n)
{
    serial_t *s = (serial_t *)t;
    while (n > 0) {
        ssize_t w = write(s->fd, buf, n);
        if (w > 0) {
            buf += w;
            n -= (size_t)w;
            continue;
        }
        if (w < 0 && errno == EINTR)
            continue;
        if (w < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            int r = wait_fd(s->fd, 1, 2000);
            if (r < 0 && errno == EINTR)
                continue;
            if (r <= 0)
                return -1;
            continue;
        }
        return -1;
    }
    return 0;
}

static long serial_read(transport_t *t, uint8_t *buf, size_t max, int timeout_ms)
{
    serial_t *s = (serial_t *)t;
    uint64_t deadline = mono_ms() + (uint64_t)(timeout_ms < 0 ? 0 : timeout_ms);
    for (;;) {
        if (digmo_interrupted)
            return 0;
        uint64_t now = mono_ms();
        int wait = now >= deadline ? 0 : (int)(deadline - now);
        int r = wait_fd(s->fd, 0, wait);
        if (r < 0) {
            if (errno == EINTR) {
                if (digmo_interrupted)
                    return 0;
                continue;
            }
            return -1;
        }
        if (r == 0)
            return 0;
        ssize_t n = read(s->fd, buf, max);
        if (n > 0)
            return (long)n;
        if (n == 0)
            return -1; /* hang-up */
        if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)
            continue;
        return -1; /* EIO (Linux) or ENXIO (macOS): the device went away */
    }
}

static void serial_close(transport_t *t)
{
    serial_t *s = (serial_t *)t;
    close(s->fd);
    free(s);
}

transport_t *plat_serial_open(const char *path, char *err, size_t errlen)
{
    int fd = open(path, O_RDWR | O_NOCTTY | O_NONBLOCK);
    if (fd < 0) {
        snprintf(err, errlen, "cannot open %s: %s", path, strerror(errno));
        return NULL;
    }
    struct termios tio;
    if (tcgetattr(fd, &tio) != 0) {
        snprintf(err, errlen, "%s is not a serial port: %s", path, strerror(errno));
        close(fd);
        return NULL;
    }
    cfmakeraw(&tio);
    cfsetispeed(&tio, B115200);
    cfsetospeed(&tio, B115200);
    tio.c_cflag |= CLOCAL | CREAD;
    tio.c_cc[VMIN] = 0;
    tio.c_cc[VTIME] = 0;
    if (tcsetattr(fd, TCSANOW, &tio) != 0) {
        snprintf(err, errlen, "cannot configure %s: %s", path, strerror(errno));
        close(fd);
        return NULL;
    }
    if (ioctl(fd, TIOCEXCL) != 0) {
        snprintf(err, errlen, "cannot lock %s (in use?): %s", path, strerror(errno));
        close(fd);
        return NULL;
    }
    tcflush(fd, TCIOFLUSH);
    serial_t *s = calloc(1, sizeof *s);
    if (!s) {
        snprintf(err, errlen, "out of memory");
        close(fd);
        return NULL;
    }
    s->fd = fd;
    s->t.write = serial_write;
    s->t.read = serial_read;
    s->t.now_ms = serial_now_ms;
    s->t.close = serial_close;
    return &s->t;
}
