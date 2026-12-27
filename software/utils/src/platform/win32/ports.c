/* Port discovery through SetupAPI: ports-class devices with VID_0483 / PID_5740. */
#include <windows.h>
#include <initguid.h>
#include <devguid.h>
#include <setupapi.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "platform.h"

static int com_number(const char *name)
{
    if (strncmp(name, "COM", 3) != 0 || name[3] < '0' || name[3] > '9')
        return -1;
    char *end;
    long v = strtol(name + 3, &end, 10);
    return *end ? -1 : (int)v;
}

static int cmp_port(const void *a, const void *b)
{
    return com_number(((const plat_port_t *)a)->path) - com_number(((const plat_port_t *)b)->path);
}

/* True if any string of a REG_MULTI_SZ list contains VID_0483&PID_5740 (case-insensitive). */
static int has_modem_id(const char *multi, size_t len)
{
    const char *p = multi, *end = multi + len;
    while (p < end && *p) {
        char up[256];
        size_t i = 0;
        for (; p[i] && i + 1 < sizeof up; i++)
            up[i] = (char)toupper((unsigned char)p[i]);
        up[i] = 0;
        if (strstr(up, "VID_0483&PID_5740"))
            return 1;
        p += strlen(p) + 1;
    }
    return 0;
}

size_t plat_list_ports(plat_port_t *out, size_t max)
{
    HDEVINFO set = SetupDiGetClassDevsA(&GUID_DEVCLASS_PORTS, NULL, NULL, DIGCF_PRESENT);
    if (set == INVALID_HANDLE_VALUE)
        return 0;
    size_t n = 0;
    SP_DEVINFO_DATA dev;
    for (DWORD idx = 0; n < max; idx++) {
        memset(&dev, 0, sizeof dev);
        dev.cbSize = sizeof dev;
        if (!SetupDiEnumDeviceInfo(set, idx, &dev))
            break;
        char ids[1024];
        DWORD got = 0;
        memset(ids, 0, sizeof ids);
        if (!SetupDiGetDeviceRegistryPropertyA(set, &dev, SPDRP_HARDWAREID, NULL, (PBYTE)ids,
                                               sizeof ids - 2, &got))
            continue;
        if (!has_modem_id(ids, sizeof ids))
            continue;
        HKEY key = SetupDiOpenDevRegKey(set, &dev, DICS_FLAG_GLOBAL, 0, DIREG_DEV, KEY_READ);
        if (key == INVALID_HANDLE_VALUE)
            continue;
        char name[64];
        DWORD len = sizeof name - 1, type = 0;
        memset(name, 0, sizeof name);
        LONG r = RegQueryValueExA(key, "PortName", NULL, &type, (LPBYTE)name, &len);
        RegCloseKey(key);
        if (r != ERROR_SUCCESS || type != REG_SZ)
            continue;
        if (com_number(name) < 0)
            continue;
        char desc[96];
        memset(desc, 0, sizeof desc);
        got = 0;
        if (!SetupDiGetDeviceRegistryPropertyA(set, &dev, SPDRP_FRIENDLYNAME, NULL, (PBYTE)desc,
                                               sizeof desc - 1, &got))
            desc[0] = 0;
        snprintf(out[n].path, sizeof out[n].path, "%.80s", name);
        snprintf(out[n].desc, sizeof out[n].desc, "%.95s", desc);
        n++;
    }
    SetupDiDestroyDeviceInfoList(set);
    qsort(out, n, sizeof out[0], cmp_port);
    return n;
}
