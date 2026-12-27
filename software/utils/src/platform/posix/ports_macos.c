/* Port discovery on macOS: IOKit serial services with a USB parent of VID 0483 / PID 5740.
   Written without access to a Mac: not yet compiled or run on macOS. */
#define _DARWIN_C_SOURCE
#include <stdio.h>
#include <string.h>

#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>
#include <IOKit/serial/IOSerialKeys.h>

#include "platform.h"
#include "port_pick.h"

#define MAX_CANDIDATES 32

/* MACH_PORT_NULL selects the default main port: kIOMainPortDefault needs macOS 12 and
   kIOMasterPortDefault is deprecated there, while the deployment target is 11. */
#define DIGMO_IO_MAIN_PORT MACH_PORT_NULL

/* Property of the service or of its nearest ancestor (the USB device); NULL if absent. */
static CFTypeRef find_property(io_object_t service, const char *key)
{
    CFStringRef k = CFStringCreateWithCString(kCFAllocatorDefault, key, kCFStringEncodingUTF8);
    if (!k)
        return NULL;
    CFTypeRef v = IORegistryEntrySearchCFProperty(
        service, kIOServicePlane, k, kCFAllocatorDefault,
        kIORegistryIterateRecursively | kIORegistryIterateParents);
    CFRelease(k);
    return v;
}

static int number_property(io_object_t service, const char *key, unsigned *out)
{
    CFTypeRef v = find_property(service, key);
    if (!v)
        return -1;
    int ok = 0;
    long long n = 0;
    if (CFGetTypeID(v) == CFNumberGetTypeID() &&
        CFNumberGetValue((CFNumberRef)v, kCFNumberLongLongType, &n))
        ok = 1;
    CFRelease(v);
    if (!ok || n < 0 || n > 0xFFFF)
        return -1;
    *out = (unsigned)n;
    return 0;
}

static void string_property(io_object_t service, const char *key, char *out, size_t n)
{
    out[0] = '\0';
    CFTypeRef v = find_property(service, key);
    if (!v)
        return;
    if (CFGetTypeID(v) == CFStringGetTypeID() &&
        !CFStringGetCString((CFStringRef)v, out, (CFIndex)n, kCFStringEncodingUTF8))
        out[0] = '\0';
    CFRelease(v);
}

size_t plat_list_ports(plat_port_t *out, size_t max)
{
    CFMutableDictionaryRef match = IOServiceMatching(kIOSerialBSDServiceValue);
    if (!match)
        return 0;
    CFDictionarySetValue(match, CFSTR(kIOSerialBSDTypeKey), CFSTR(kIOSerialBSDAllTypes));
    io_iterator_t it = IO_OBJECT_NULL;
    /* IOServiceGetMatchingServices consumes the reference to match */
    if (IOServiceGetMatchingServices(DIGMO_IO_MAIN_PORT, match, &it) != KERN_SUCCESS)
        return 0;

    port_cand_t cand[MAX_CANDIDATES];
    size_t n = 0;
    io_object_t service;
    while ((service = IOIteratorNext(it)) != IO_OBJECT_NULL) {
        if (n < MAX_CANDIDATES) {
            port_cand_t *c = &cand[n];
            memset(c, 0, sizeof *c);
            CFTypeRef path = IORegistryEntryCreateCFProperty(service, CFSTR(kIOCalloutDeviceKey),
                                                             kCFAllocatorDefault, 0);
            int have_path = 0;
            if (path) {
                if (CFGetTypeID(path) == CFStringGetTypeID() &&
                    CFStringGetCString((CFStringRef)path, c->path, (CFIndex)sizeof c->path,
                                       kCFStringEncodingUTF8))
                    have_path = 1;
                CFRelease(path);
            }
            if (have_path && number_property(service, "idVendor", &c->vid) == 0 &&
                number_property(service, "idProduct", &c->pid) == 0) {
                string_property(service, "USB Product Name", c->desc, sizeof c->desc);
                if (!c->desc[0])
                    string_property(service, "kUSBProductString", c->desc, sizeof c->desc);
                n++;
            }
        }
        IOObjectRelease(service);
    }
    IOObjectRelease(it);
    return port_pick(cand, n, out, max);
}
