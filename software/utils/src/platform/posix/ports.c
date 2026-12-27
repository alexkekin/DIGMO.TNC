/* Port discovery through sysfs: ttyACM devices with VID 0483 / PID 5740. */
#define _DEFAULT_SOURCE
#define _DARWIN_C_SOURCE
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "platform.h"
#include "posix_ports.h"

static int read_line(const char *path, char *out, size_t n)
{
    FILE *f = fopen(path, "r");
    if (!f)
        return -1;
    char *r = fgets(out, (int)n, f);
    fclose(f);
    if (!r)
        return -1;
    out[strcspn(out, "\r\n")] = 0;
    return 0;
}

static int acm_number(const char *name)
{
    if (strncmp(name, "ttyACM", 6) != 0 || name[6] < '0' || name[6] > '9')
        return -1;
    char *end;
    long v = strtol(name + 6, &end, 10);
    return *end ? -1 : (int)v;
}

static int cmp_port(const void *a, const void *b)
{
    int x = acm_number(strrchr(((const plat_port_t *)a)->path, '/') + 1);
    int y = acm_number(strrchr(((const plat_port_t *)b)->path, '/') + 1);
    return x - y;
}

size_t posix_list_ports_in(const char *sysfs_root, plat_port_t *out, size_t max)
{
    DIR *d = opendir(sysfs_root);
    if (!d)
        return 0;
    size_t n = 0;
    struct dirent *e;
    while (n < max && (e = readdir(d)) != NULL) {
        if (acm_number(e->d_name) < 0)
            continue;
        char p[512], vid[32], pid[32];
        snprintf(p, sizeof p, "%s/%s/device/../idVendor", sysfs_root, e->d_name);
        if (read_line(p, vid, sizeof vid) != 0)
            continue;
        snprintf(p, sizeof p, "%s/%s/device/../idProduct", sysfs_root, e->d_name);
        if (read_line(p, pid, sizeof pid) != 0)
            continue;
        if (strcasecmp(vid, "0483") != 0 || strcasecmp(pid, "5740") != 0)
            continue;
        snprintf(p, sizeof p, "%s/%s/device/../product", sysfs_root, e->d_name);
        char desc[96];
        if (read_line(p, desc, sizeof desc) != 0)
            desc[0] = 0;
        snprintf(out[n].path, sizeof out[n].path, "/dev/%.80s", e->d_name);
        snprintf(out[n].desc, sizeof out[n].desc, "%.95s", desc);
        n++;
    }
    closedir(d);
    qsort(out, n, sizeof out[0], cmp_port);
    return n;
}

size_t plat_list_ports(plat_port_t *out, size_t max)
{
    return posix_list_ports_in("/sys/class/tty", out, max);
}
