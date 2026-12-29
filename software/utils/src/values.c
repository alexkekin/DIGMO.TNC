#include "values.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "kiss_hw.h"

static const struct {
    const char *name;
    int min, max;
} g_info[SET_COUNT] = {
    [SET_MODEM] = {"modem", KISS_HW_MODEM_1200, KISS_HW_MODEM_M17},
    [SET_INPUT_GAIN] = {"input-gain", 0, 4},
    [SET_INPUT_TWIST] = {"input-twist", -3, 9},
    [SET_OUTPUT_GAIN] = {"output-gain", 0, 255},
    [SET_OUTPUT_TWIST] = {"output-twist", 0, 100},
    [SET_PASSALL] = {"passall", 0, 1},
    [SET_PTT] = {"ptt", 0, 1},
    [SET_TXDELAY] = {"txdelay", 0, 255},
    [SET_PERSIST] = {"persist", 0, 255},
    [SET_SLOTTIME] = {"slottime", 0, 255},
    [SET_TXTAIL] = {"txtail", 0, 255},
    [SET_DUPLEX] = {"duplex", 0, 1},
    [SET_M17_CAN] = {"m17-can", 0, 15},
    [SET_M17_TX_INVERT] = {"m17-tx-invert", 0, 1},
    [SET_FX25] = {"fx25", TNC_FX25_OFF, TNC_FX25_AUTO},
};

/* Amplifier gain by input-gain step. */
static const int k_pga_gain[5] = {-1, -3, -7, -15, -31};

bool values_is_kiss_param(setting_id_t id)
{
    return id >= SET_TXDELAY && id <= SET_DUPLEX;
}

const char *values_name(setting_id_t id)
{
    return (unsigned)id < SET_COUNT ? g_info[id].name : "?";
}

static void fail(char *err, size_t n, const char *name, const char *msg)
{
    if (err && n) {
        snprintf(err, n, "%s: %s", name, msg);
    }
}

static bool is_time_param(setting_id_t id)
{
    return id == SET_TXDELAY || id == SET_SLOTTIME || id == SET_TXTAIL;
}

/* Parses a whole string as a decimal integer. */
static bool parse_int(const char *s, int *v)
{
    char *end;
    long x;
    if (*s == '\0') {
        return false;
    }
    x = strtol(s, &end, 10);
    if (*end != '\0' || x < -100000 || x > 100000) {
        return false;
    }
    *v = (int)x;
    return true;
}

bool values_parse_setting(const char *arg, setting_t *out, char *err, size_t errlen)
{
    const char *eq = strchr(arg, '=');
    char name[32];
    char val[32];
    char msg[64];
    size_t nlen;
    int id, v = 0;

    if (!eq) {
        fail(err, errlen, arg, "expected NAME=VALUE");
        return false;
    }
    nlen = (size_t)(eq - arg);
    if (nlen == 0 || nlen >= sizeof name || strlen(eq + 1) >= sizeof val) {
        fail(err, errlen, arg, "bad setting");
        return false;
    }
    memcpy(name, arg, nlen);
    name[nlen] = '\0';
    strcpy(val, eq + 1);

    if (strchr(name, '.') != NULL) {
        fail(err, errlen, arg, "port suffixes are not used (single KISS port 0)");
        return false;
    }
    for (id = 0; id < SET_COUNT; id++) {
        if (strcmp(name, g_info[id].name) == 0) {
            break;
        }
    }
    if (id == SET_COUNT) {
        fail(err, errlen, name, "unknown setting");
        return false;
    }

    if (id == SET_MODEM) {
        if (!strcmp(val, "1200")) {
            v = KISS_HW_MODEM_1200;
        } else if (!strcmp(val, "300")) {
            v = KISS_HW_MODEM_300;
        } else if (!strcmp(val, "9600")) {
            v = KISS_HW_MODEM_9600;
        } else if (!strcmp(val, "m17") || !strcmp(val, "M17")) {
            v = KISS_HW_MODEM_M17;
        } else {
            fail(err, errlen, name, "expected 1200, 300, 9600 or m17");
            return false;
        }
    } else if (id == SET_FX25) {
        if (!strcmp(val, "off") || !strcmp(val, "0")) {
            v = TNC_FX25_OFF;
        } else if (!strcmp(val, "16")) {
            v = TNC_FX25_16;
        } else if (!strcmp(val, "32")) {
            v = TNC_FX25_32;
        } else if (!strcmp(val, "64")) {
            v = TNC_FX25_64;
        } else if (!strcmp(val, "auto")) {
            v = TNC_FX25_AUTO;
        } else {
            fail(err, errlen, name, "expected off, 16, 32, 64 or auto");
            return false;
        }
    } else if (id == SET_PASSALL || id == SET_M17_TX_INVERT) {
        if (!strcmp(val, "on") || !strcmp(val, "1")) {
            v = 1;
        } else if (!strcmp(val, "off") || !strcmp(val, "0")) {
            v = 0;
        } else {
            fail(err, errlen, name, "expected on or off");
            return false;
        }
    } else if (id == SET_PTT) {
        if (!strcmp(val, "multiplex") || !strcmp(val, "1")) {
            v = 1;
        } else if (!strcmp(val, "simplex") || !strcmp(val, "0")) {
            v = 0;
        } else {
            fail(err, errlen, name, "expected simplex or multiplex");
            return false;
        }
    } else if (id == SET_DUPLEX) {
        if (!strcmp(val, "full") || !strcmp(val, "1")) {
            v = 1;
        } else if (!strcmp(val, "half") || !strcmp(val, "0")) {
            v = 0;
        } else {
            fail(err, errlen, name, "expected full or half");
            return false;
        }
    } else if (is_time_param((setting_id_t)id)) {
        size_t l = strlen(val);
        bool units = false;
        if (l > 2 && !strcmp(val + l - 2, "ms")) {
            val[l - 2] = '\0';
        } else if (l > 1 && val[l - 1] == 'u') {
            val[l - 1] = '\0';
            units = true;
        }
        if (!parse_int(val, &v) || v < 0) {
            fail(err, errlen, name, "expected milliseconds or N units (suffix u)");
            return false;
        }
        if (!units) {
            if (v % 10 != 0) {
                fail(err, errlen, name, "milliseconds must be a multiple of 10");
                return false;
            }
            v /= 10;
        }
    } else if (!parse_int(val, &v)) {
        fail(err, errlen, name, "expected an integer");
        return false;
    }

    if (v < g_info[id].min || v > g_info[id].max) {
        snprintf(msg, sizeof msg, "out of range (%d..%d)", g_info[id].min, g_info[id].max);
        fail(err, errlen, name, msg);
        return false;
    }
    out->id = (setting_id_t)id;
    out->raw = v;
    return true;
}

void values_format(setting_id_t id, int raw, char *buf, size_t n)
{
    switch (id) {
    case SET_MODEM:
        if (raw == KISS_HW_MODEM_1200) {
            snprintf(buf, n, "1200 (AFSK 1200)");
        } else if (raw == KISS_HW_MODEM_300) {
            snprintf(buf, n, "300 (AFSK 300)");
        } else if (raw == KISS_HW_MODEM_9600) {
            snprintf(buf, n, "9600 (FSK 9600 G3RUH)");
        } else if (raw == KISS_HW_MODEM_M17) {
            snprintf(buf, n, "m17 (M17 Packet)");
        } else {
            snprintf(buf, n, "unknown (%d)", raw);
        }
        break;
    case SET_INPUT_GAIN:
        if (raw >= 0 && raw <= 4) {
            snprintf(buf, n, "%d (x%d)", raw, k_pga_gain[raw]);
        } else {
            snprintf(buf, n, "%d", raw);
        }
        break;
    case SET_INPUT_TWIST:
        snprintf(buf, n, "%+d dB", raw);
        break;
    case SET_OUTPUT_GAIN:
        snprintf(buf, n, "%d (%.1f dB)", raw, (raw - 255) * 0.1);
        break;
    case SET_OUTPUT_TWIST: {
        int mark = raw >= 50 ? (100 - raw) * 2 : 100;
        int space = raw < 50 ? raw * 2 : 100;
        snprintf(buf, n, "%d (mark %d %%, space %d %%)", raw, mark, space);
        break;
    }
    case SET_PASSALL:
    case SET_M17_TX_INVERT:
        snprintf(buf, n, "%s", raw ? "on" : "off");
        break;
    case SET_FX25:
        if (raw == TNC_FX25_OFF) {
            snprintf(buf, n, "off");
        } else if (raw == TNC_FX25_16) {
            snprintf(buf, n, "16");
        } else if (raw == TNC_FX25_32) {
            snprintf(buf, n, "32");
        } else if (raw == TNC_FX25_64) {
            snprintf(buf, n, "64");
        } else if (raw == TNC_FX25_AUTO) {
            snprintf(buf, n, "auto");
        } else {
            snprintf(buf, n, "unknown (%d)", raw);
        }
        break;
    case SET_TXDELAY:
    case SET_SLOTTIME:
    case SET_TXTAIL:
        snprintf(buf, n, "%d ms", raw * 10);
        break;
    case SET_PERSIST:
        snprintf(buf, n, "%d (%.1f %%)", raw, (raw + 1) / 256.0 * 100.0);
        break;
    case SET_PTT:
        snprintf(buf, n, "%s", raw ? "multiplex" : "simplex");
        break;
    case SET_DUPLEX:
        snprintf(buf, n, "%s", raw ? "full" : "half");
        break;
    default:
        snprintf(buf, n, "%d", raw);
        break;
    }
}

double values_level_pct(uint16_t vpp)
{
    return vpp / 65520.0 * 100.0;
}

double values_level_dbfs(uint16_t vpp)
{
    if (vpp == 0) {
        return -INFINITY;
    }
    return 20.0 * log10(vpp / 65520.0);
}

double values_twist_db(int16_t q8)
{
    return q8 / 256.0;
}
