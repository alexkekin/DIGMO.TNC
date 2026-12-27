/* Win32 odds and ends: Ctrl+C, tty check, ANSI mode, timestamps. */
#include <windows.h>
#include <io.h>
#include <stdio.h>
#include <string.h>

#include "interrupt.h"
#include "platform.h"

/* Runs on a separate thread: setting the flag is all it may do. */
static BOOL WINAPI on_ctrl(DWORD type)
{
    if (type == CTRL_C_EVENT || type == CTRL_BREAK_EVENT) {
        digmo_interrupted = 1;
        return TRUE;
    }
    if (type == CTRL_CLOSE_EVENT || type == CTRL_LOGOFF_EVENT || type == CTRL_SHUTDOWN_EVENT) {
        /* The process is killed when this handler returns (or after a few seconds): set the
           flag, then give the main thread time to send the stop frames (0A / 0D). */
        digmo_interrupted = 1;
        Sleep(1500);
        return TRUE;
    }
    return FALSE;
}

void plat_install_interrupt(void)
{
    SetConsoleCtrlHandler(on_ctrl, TRUE);
}

bool plat_isatty(FILE *f)
{
    return _isatty(_fileno(f)) != 0;
}

void plat_enable_ansi(void)
{
    HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD mode;
    if (h != INVALID_HANDLE_VALUE && GetConsoleMode(h, &mode))
        SetConsoleMode(h, mode | 0x0004 /* ENABLE_VIRTUAL_TERMINAL_PROCESSING */);
}

void plat_timestamp(char out[13])
{
    SYSTEMTIME t;
    GetLocalTime(&t);
    snprintf(out, 13, "%02u:%02u:%02u.%03u", (unsigned)(t.wHour % 24), (unsigned)(t.wMinute % 60),
             (unsigned)(t.wSecond % 60), (unsigned)(t.wMilliseconds % 1000));
}

void plat_datetime(char out[20])
{
    SYSTEMTIME t;
    GetLocalTime(&t);
    snprintf(out, 20, "%04u-%02u-%02u %02u:%02u:%02u", (unsigned)(t.wYear % 10000),
             (unsigned)(t.wMonth % 100), (unsigned)(t.wDay % 100), (unsigned)(t.wHour % 24),
             (unsigned)(t.wMinute % 60), (unsigned)(t.wSecond % 60));
}

void plat_sleep_ms(int ms)
{
    Sleep((DWORD)ms);
}
