/* POSIX odds and ends: Ctrl+C, tty check, timestamps. */
#define _DEFAULT_SOURCE
#define _DARWIN_C_SOURCE
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#include "interrupt.h"
#include "platform.h"

static void on_sigint(int sig)
{
    (void)sig;
    digmo_interrupted = 1;
}

void plat_install_interrupt(void)
{
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_sigint;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0; /* no SA_RESTART: blocking calls return EINTR */
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL); /* kill, systemd stop */
    sigaction(SIGHUP, &sa, NULL);  /* terminal closed */
    /* a closed pipe must not kill the process before it can send the stop frames: writes fail
       with EPIPE instead, which takes the I/O error path */
    signal(SIGPIPE, SIG_IGN);
}

bool plat_isatty(FILE *f)
{
    return isatty(fileno(f)) != 0;
}

void plat_enable_ansi(void) {}

void plat_timestamp(char out[13])
{
    struct timeval tv;
    gettimeofday(&tv, NULL);
    time_t sec = tv.tv_sec;
    struct tm tm;
    localtime_r(&sec, &tm);
    char hms[32];
    strftime(hms, sizeof hms, "%H:%M:%S", &tm);
    unsigned ms = (unsigned)(tv.tv_usec / 1000) % 1000u;
    memcpy(out, hms, 8);
    out[8] = '.';
    out[9] = (char)('0' + ms / 100);
    out[10] = (char)('0' + ms / 10 % 10);
    out[11] = (char)('0' + ms % 10);
    out[12] = 0;
}

void plat_datetime(char out[20])
{
    time_t sec = time(NULL);
    struct tm tm;
    localtime_r(&sec, &tm);
    char buf[64];
    strftime(buf, sizeof buf, "%Y-%m-%d %H:%M:%S", &tm);
    memcpy(out, buf, 19);
    out[19] = 0;
}

void plat_sleep_ms(int ms)
{
    struct timespec ts = {ms / 1000, (long)(ms % 1000) * 1000000L};
    nanosleep(&ts, NULL); /* EINTR on Ctrl+C: the caller checks digmo_interrupted */
}
