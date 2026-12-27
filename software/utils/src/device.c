#include "device.h"

#include <string.h>

#include "digmo.h"
#include "kiss_hw.h"

#define DEVICE_DRAIN_MS 100
#define DEVICE_ID_PREFIX "DIGMO.TNC"

int link_status_to_exit(int link_status)
{
    switch (link_status) {
    case LINK_OK:      return DIGMO_EXIT_OK;
    case LINK_TIMEOUT: return DIGMO_EXIT_TIMEOUT;
    case LINK_INTR:    return DIGMO_EXIT_TIMEOUT;
    default:           return DIGMO_EXIT_PORT; /* LINK_IO */
    }
}

/* Request a string value (sub byte + ASCII) on port 0 into out. */
static int get_string(link_t *l, uint8_t sub, char *out, size_t max, int timeout_ms)
{
    link_frame_t f;
    int st = link_request(l, 0, &sub, 1, sub, -1, &f, timeout_ms);
    if (st != LINK_OK) {
        return st;
    }
    size_t n = f.len - 1;
    if (n > max - 1) {
        n = max - 1;
    }
    memcpy(out, &f.data[1], n);
    out[n] = '\0';
    return LINK_OK;
}

int device_check(link_t *l, device_info_t *info, int timeout_ms, FILE *err,
                 const char *port)
{
    memset(info, 0, sizeof *info);
    link_drain(l, DEVICE_DRAIN_MS);
    int st = get_string(l, KISS_HW_GET_HARDWARE_VERSION, info->hw, sizeof info->hw, timeout_ms);
    if (st != LINK_OK) {
        return link_status_to_exit(st);
    }
    if (strncmp(info->hw, DEVICE_ID_PREFIX, strlen(DEVICE_ID_PREFIX)) != 0) {
        if (err != NULL) {
            fprintf(err, "digmo: the device on %s is not a DIGMO.TNC (hardware \"%s\")\n",
                    port != NULL ? port : "the port", info->hw);
        }
        return DIGMO_EXIT_NOT_DIGMO;
    }
    st = get_string(l, KISS_HW_GET_FIRMWARE_VERSION, info->fw, sizeof info->fw, timeout_ms);
    if (st != LINK_OK) {
        return link_status_to_exit(st);
    }
    if (strcmp(info->fw, KISS_HW_FW_VERSION) != 0 && err != NULL) {
        fprintf(err, "warning: modem firmware %s, digmo was built for firmware %s\n", info->fw,
                KISS_HW_FW_VERSION);
    }
    return DIGMO_EXIT_OK;
}
