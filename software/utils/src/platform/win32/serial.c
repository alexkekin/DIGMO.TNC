/* Win32 serial port transport: 115200 8N1 on \\.\COMn, polled reads in slices of <= 100 ms. */
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "interrupt.h"
#include "platform.h"

typedef struct {
    transport_t t; /* first member */
    HANDLE h;
} serial_t;

static uint64_t serial_now_ms(transport_t *t)
{
    (void)t;
    return (uint64_t)GetTickCount64();
}

static int serial_write(transport_t *t, const uint8_t *buf, size_t n)
{
    serial_t *s = (serial_t *)t;
    while (n > 0) {
        DWORD w = 0;
        DWORD chunk = n > 4096 ? 4096 : (DWORD)n;
        if (!WriteFile(s->h, buf, chunk, &w, NULL) || w == 0)
            return -1;
        buf += w;
        n -= w;
    }
    return 0;
}

static int set_read_timeout(HANDLE h, DWORD ms)
{
    COMMTIMEOUTS to;
    memset(&to, 0, sizeof to);
    to.ReadIntervalTimeout = MAXDWORD;
    to.ReadTotalTimeoutMultiplier = MAXDWORD;
    to.ReadTotalTimeoutConstant = ms ? ms : 1; /* 0 would mean "no timeout" */
    to.WriteTotalTimeoutConstant = 2000;
    return SetCommTimeouts(h, &to) ? 0 : -1;
}

static long serial_read(transport_t *t, uint8_t *buf, size_t max, int timeout_ms)
{
    serial_t *s = (serial_t *)t;
    uint64_t deadline = GetTickCount64() + (uint64_t)(timeout_ms < 0 ? 0 : timeout_ms);
    for (;;) {
        if (digmo_interrupted)
            return 0;
        uint64_t now = GetTickCount64();
        uint64_t left = now >= deadline ? 0 : deadline - now;
        DWORD slice = left > 100 ? 100 : (DWORD)left;
        if (set_read_timeout(s->h, slice) != 0)
            return -1;
        DWORD got = 0;
        DWORD want = max > 4096 ? 4096 : (DWORD)max;
        if (!ReadFile(s->h, buf, want, &got, NULL))
            return -1;
        if (got > 0)
            return (long)got;
        if (GetTickCount64() >= deadline)
            return 0;
    }
}

static void serial_close(transport_t *t)
{
    serial_t *s = (serial_t *)t;
    CloseHandle(s->h);
    free(s);
}

transport_t *plat_serial_open(const char *path, char *err, size_t errlen)
{
    char full[128];
    if (strncmp(path, "\\\\.\\", 4) == 0)
        snprintf(full, sizeof full, "%s", path);
    else
        snprintf(full, sizeof full, "\\\\.\\%s", path);
    HANDLE h = CreateFileA(full, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        DWORD e = GetLastError();
        const char *why = e == ERROR_FILE_NOT_FOUND ? "no such port"
                          : e == ERROR_ACCESS_DENIED ? "access denied (in use?)"
                                                     : "open failed";
        snprintf(err, errlen, "cannot open %s: %s (error %lu)", path, why, (unsigned long)e);
        return NULL;
    }
    DCB dcb;
    memset(&dcb, 0, sizeof dcb);
    dcb.DCBlength = sizeof dcb;
    if (!GetCommState(h, &dcb)) {
        snprintf(err, errlen, "%s is not a serial port (error %lu)", path,
                 (unsigned long)GetLastError());
        CloseHandle(h);
        return NULL;
    }
    dcb.BaudRate = CBR_115200;
    dcb.ByteSize = 8;
    dcb.Parity = NOPARITY;
    dcb.StopBits = ONESTOPBIT;
    dcb.fBinary = TRUE;
    dcb.fParity = FALSE;
    dcb.fOutxCtsFlow = FALSE;
    dcb.fOutxDsrFlow = FALSE;
    dcb.fDtrControl = DTR_CONTROL_ENABLE;
    dcb.fDsrSensitivity = FALSE;
    dcb.fOutX = FALSE;
    dcb.fInX = FALSE;
    dcb.fNull = FALSE;
    dcb.fRtsControl = RTS_CONTROL_ENABLE;
    dcb.fAbortOnError = FALSE;
    if (!SetCommState(h, &dcb) || set_read_timeout(h, 100) != 0) {
        snprintf(err, errlen, "cannot configure %s (error %lu)", path,
                 (unsigned long)GetLastError());
        CloseHandle(h);
        return NULL;
    }
    PurgeComm(h, PURGE_RXCLEAR | PURGE_TXCLEAR);
    serial_t *s = calloc(1, sizeof *s);
    if (!s) {
        snprintf(err, errlen, "out of memory");
        CloseHandle(h);
        return NULL;
    }
    s->h = h;
    s->t.write = serial_write;
    s->t.read = serial_read;
    s->t.now_ms = serial_now_ms;
    s->t.close = serial_close;
    return &s->t;
}
