#include "cmd_settings.h"

#include <string.h>

#include "ax25_call.h"
#include "cmd_diag.h"
#include "device.h"
#include "digmo.h"
#include "kiss_hw.h"

#define MAX_SETS 32

/* Request `sub` on port 0; the value is the reply data after the sub byte (8 or 16 bit). */
static int get_value(link_t *l, uint8_t sub, int timeout_ms, int *value)
{
    link_frame_t f;
    int st = link_request(l, 0, &sub, 1, sub, -1, &f, timeout_ms);
    if (st != LINK_OK) {
        return st;
    }
    if (f.len >= 3) {
        *value = f.data[1] << 8 | f.data[2];
    } else if (f.len == 2) {
        *value = f.data[1];
    } else {
        return LINK_IO;
    }
    return LINK_OK;
}

static const struct {
    setting_id_t id;
    uint8_t sub;
    bool is_signed;
} k_audio_get[] = {
    {SET_INPUT_GAIN, KISS_HW_GET_INPUT_GAIN, false},
    {SET_INPUT_TWIST, KISS_HW_GET_INPUT_TWIST, true},
    {SET_OUTPUT_GAIN, KISS_HW_GET_OUTPUT_GAIN, false},
    {SET_OUTPUT_TWIST, KISS_HW_GET_OUTPUT_TWIST, false},
    {SET_PASSALL, KISS_HW_GET_PASSALL, false},
    {SET_PTT, KISS_HW_GET_PTT_CHANNEL, false},
};

static const uint8_t k_kiss_get[] = {
    KISS_HW_GET_TXDELAY, KISS_HW_GET_PERSIST, KISS_HW_GET_TIMESLOT, KISS_HW_GET_TXTAIL,
    KISS_HW_GET_DUPLEX,
};

static int fx25_get(link_t *l, int timeout_ms, int *mode)
{
    const uint8_t req[] = {KISS_HW_FX25, KISS_HW_FX25_GET};
    link_frame_t f;
    int st = link_request(l, 0, req, sizeof req, KISS_HW_FX25, KISS_HW_FX25_GET, &f, timeout_ms);
    if (st != LINK_OK) {
        return st;
    }
    if (f.len < 3) {
        return LINK_IO;
    }
    *mode = f.data[2];
    return LINK_OK;
}

static int m17_get(link_t *l, int timeout_ms, int *can, int *tx_invert)
{
    const uint8_t req[] = {KISS_HW_M17, KISS_HW_M17_GET};
    link_frame_t f;
    int st = link_request(l, 0, req, sizeof req, KISS_HW_M17, KISS_HW_M17_GET, &f, timeout_ms);
    if (st != LINK_OK) {
        return st;
    }
    if (f.len < 4) {
        return LINK_IO;
    }
    *can = f.data[2];
    *tx_invert = f.data[3];
    return LINK_OK;
}

static int modem_supports_m17(link_t *l, int timeout_ms, bool *supported)
{
    const uint8_t req[] = {KISS_HW_EXTENDED, KISS_HW_EXT_GET_MODEM_TYPES};
    link_frame_t f;
    int st = link_request(l, 0, req, sizeof req, KISS_HW_EXTENDED, KISS_HW_EXT_GET_MODEM_TYPES, &f,
                          timeout_ms);
    if (st != LINK_OK) {
        return st;
    }
    *supported = false;
    for (size_t i = 2; i < f.len; i++) {
        if (f.data[i] == KISS_HW_MODEM_M17) {
            *supported = true;
            break;
        }
    }
    return LINK_OK;
}

int settings_read(link_t *l, const cmd_ctx_t *c, int raw[SET_COUNT])
{
    {
        const uint8_t req[] = {KISS_HW_EXTENDED, KISS_HW_EXT_GET_MODEM_TYPE};
        link_frame_t f;
        int st = link_request(l, 0, req, sizeof req, KISS_HW_EXTENDED,
                              KISS_HW_EXT_GET_MODEM_TYPE, &f, c->timeout_ms);
        if (st != LINK_OK) {
            return link_status_to_exit(st);
        }
        raw[SET_MODEM] = f.len >= 3 ? f.data[2] : 0;
    }
    {
        bool has_m17 = false;
        int st = modem_supports_m17(l, c->timeout_ms, &has_m17);
        if (st != LINK_OK) {
            return link_status_to_exit(st);
        }
        if (has_m17) {
            st = m17_get(l, c->timeout_ms, &raw[SET_M17_CAN], &raw[SET_M17_TX_INVERT]);
            if (st != LINK_OK) {
                return link_status_to_exit(st);
            }
        } else {
            raw[SET_M17_CAN] = -1;
            raw[SET_M17_TX_INVERT] = -1;
        }
        /* FX.25 (0xCB): optional on older firmware (timeout -> -1, hidden in get). */
        st = fx25_get(l, c->timeout_ms, &raw[SET_FX25]);
        if (st == LINK_TIMEOUT) {
            raw[SET_FX25] = -1;
        } else if (st != LINK_OK) {
            return link_status_to_exit(st);
        }
    }
    for (size_t i = 0; i < sizeof k_audio_get / sizeof k_audio_get[0]; i++) {
        int v;
        int st = get_value(l, k_audio_get[i].sub, c->timeout_ms, &v);
        if (st != LINK_OK) {
            return link_status_to_exit(st);
        }
        if (k_audio_get[i].is_signed) {
            v = (int8_t)v;
        }
        raw[k_audio_get[i].id] = v;
    }
    for (size_t i = 0; i < sizeof k_kiss_get; i++) {
        int v;
        int st = get_value(l, k_kiss_get[i], c->timeout_ms, &v);
        if (st != LINK_OK) {
            return link_status_to_exit(st);
        }
        raw[SET_TXDELAY + (int)i] = v;
    }
    return DIGMO_EXIT_OK;
}

/* Input limits (info, get -v). */
static int print_limits(link_t *l, const cmd_ctx_t *c, FILE *out)
{
    static const struct {
        const char *label;
        uint8_t sub;
        bool is_signed;
    } rows[] = {
        {"input-gain min", KISS_HW_GET_MIN_INPUT_GAIN, false},
        {"input-gain max", KISS_HW_GET_MAX_INPUT_GAIN, false},
        {"input-twist min", KISS_HW_GET_MIN_INPUT_TWIST, true},
        {"input-twist max", KISS_HW_GET_MAX_INPUT_TWIST, true},
    };
    for (size_t i = 0; i < sizeof rows / sizeof rows[0]; i++) {
        int v;
        int st = get_value(l, rows[i].sub, c->timeout_ms, &v);
        if (st != LINK_OK) {
            return link_status_to_exit(st);
        }
        if (rows[i].is_signed) {
            v = (int8_t)v;
        }
        fprintf(out, "%-16s %d\n", rows[i].label, v);
    }
    return DIGMO_EXIT_OK;
}

/* Digipeater callsign ("none" when unset) via C5 01. */
static const char *bt_mode_name(uint8_t mode)
{
    if (mode == 1)
        return "app";
    if (mode == 2)
        return "eeprom";
    if (mode == 3)
        return "flash";
    return "off";
}

static int bt_get_status(link_t *l, int timeout_ms, bool *present, bool *enable,
                         bool *connected, uint8_t *mode)
{
    const uint8_t req[] = {KISS_HW_BT, KISS_HW_BT_STATUS};
    link_frame_t f;
    int st = link_request(l, 0, req, sizeof req, KISS_HW_BT, KISS_HW_BT_STATUS, &f, timeout_ms);
    if (st != LINK_OK) {
        return st;
    }
    if (f.len < 6) {
        return LINK_IO;
    }
    *present = f.data[2] != 0;
    *enable = f.data[3] != 0;
    *connected = f.data[4] != 0;
    *mode = f.data[5];
    return LINK_OK;
}

static int digi_get_call(link_t *l, int timeout_ms, char *out, size_t max)
{
    const uint8_t req[] = {KISS_HW_DIGI, KISS_HW_DIGI_GET_CALL};
    link_frame_t f;
    int st = link_request(l, 0, req, sizeof req, KISS_HW_DIGI, KISS_HW_DIGI_GET_CALL, &f,
                          timeout_ms);
    if (st != LINK_OK) {
        return st;
    }
    size_t n = f.len >= 2 ? f.len - 2 : 0;
    if (n == 0) {
        snprintf(out, max, "none");
        return LINK_OK;
    }
    n = n < max - 1 ? n : max - 1;
    memcpy(out, &f.data[2], n);
    out[n] = '\0';
    return LINK_OK;
}

/* ASCII case-insensitive compare with a lower-case literal (no locale, portable). */
static bool is_word_nocase(const char *text, const char *word)
{
    for (; *text != '\0' && *word != '\0'; text++, word++) {
        char ch = (*text >= 'A' && *text <= 'Z') ? (char)(*text - 'A' + 'a') : *text;
        if (ch != *word) {
            return false;
        }
    }
    return *text == *word;
}

/* "none" (any case) or a valid, non-alias callsign; out gets "none" or the upper-case text. */
static bool parse_digi_call(const char *text, char *out, size_t max, char *err, size_t errlen)
{
    ax25_call_t call;
    if (is_word_nocase(text, "none")) {
        snprintf(out, max, "none");
        return true;
    }
    if (*text == '\0' || !ax25_call_parse(text, strlen(text), &call)) {
        snprintf(err, errlen,
                 "digi-call: expected CALL[-SSID] (1..6 letters or digits, SSID 0..15) or none");
        return false;
    }
    if (ax25_call_is_alias(&call)) {
        snprintf(err, errlen, "digi-call: WIDEn, TRACEn and RELAY are path aliases, not a station call");
        return false;
    }
    ax25_call_format(&call, out, max);
    return true;
}

static int get_string(link_t *l, uint8_t sub, int timeout_ms, char *out, size_t max)
{
    link_frame_t f;
    int st = link_request(l, 0, &sub, 1, sub, -1, &f, timeout_ms);
    if (st != LINK_OK) {
        return st;
    }
    size_t n = f.len - 1 < max - 1 ? f.len - 1 : max - 1;
    memcpy(out, &f.data[1], n);
    out[n] = '\0';
    return LINK_OK;
}

static const char *type_name(int t)
{
    if (t == KISS_HW_MODEM_1200) {
        return "AFSK 1200";
    }
    if (t == KISS_HW_MODEM_300) {
        return "AFSK 300";
    }
    if (t == KISS_HW_MODEM_9600) {
        return "FSK 9600";
    }
    if (t == KISS_HW_MODEM_M17) {
        return "M17 Packet";
    }
    return "unknown";
}

int cmd_info(link_t *l, const cmd_ctx_t *c, FILE *out)
{
    char hw[64], fw[32], serial[48];
    link_frame_t f;
    int st;
    uint8_t sub;

    diag_report(l, c, out, NULL); /* an old firmware without statistics: skipped silently */
    if ((st = get_string(l, KISS_HW_GET_HARDWARE_VERSION, c->timeout_ms, hw, sizeof hw)) != LINK_OK ||
        (st = get_string(l, KISS_HW_GET_FIRMWARE_VERSION, c->timeout_ms, fw, sizeof fw)) != LINK_OK ||
        (st = get_string(l, KISS_HW_GET_SERIAL_NUMBER, c->timeout_ms, serial, sizeof serial)) != LINK_OK) {
        return link_status_to_exit(st);
    }
    fprintf(out, "Hardware       %s\nFirmware       %s\nSerial         %s\n", hw, fw, serial);

    sub = KISS_HW_GET_API_VERSION;
    if ((st = link_request(l, 0, &sub, 1, sub, -1, &f, c->timeout_ms)) != LINK_OK) {
        return link_status_to_exit(st);
    }
    if (f.len >= 3) {
        fprintf(out, "API            %d.%d\n", f.data[1], f.data[2]);
    }

    sub = KISS_HW_GET_CAPABILITIES;
    if ((st = link_request(l, 0, &sub, 1, sub, -1, &f, c->timeout_ms)) != LINK_OK) {
        return link_status_to_exit(st);
    }
    if (f.len >= 3) {
        unsigned caps = (unsigned)(f.data[1] << 8 | f.data[2]);
        static const struct {
            unsigned bit;
            const char *name;
        } flags[] = {
            {0x0002, "eeprom-save"}, {0x0004, "input-auto-adjust"}, {0x0800, "firmware-version"},
        };
        const char *sep = "";
        fprintf(out, "Capabilities   0x%04X (", caps);
        for (size_t i = 0; i < sizeof flags / sizeof flags[0]; i++) {
            if (caps & flags[i].bit) {
                fprintf(out, "%s%s", sep, flags[i].name);
                sep = ", ";
            }
        }
        fprintf(out, ")\n");
    }

    {
        const uint8_t req_type[] = {KISS_HW_EXTENDED, KISS_HW_EXT_GET_MODEM_TYPE};
        if ((st = link_request(l, 0, req_type, sizeof req_type, KISS_HW_EXTENDED,
                               KISS_HW_EXT_GET_MODEM_TYPE, &f, c->timeout_ms)) != LINK_OK) {
            return link_status_to_exit(st);
        }
        fprintf(out, "Modem          %s\n", f.len >= 3 ? type_name(f.data[2]) : "unknown");

        const uint8_t req_types[] = {KISS_HW_EXTENDED, KISS_HW_EXT_GET_MODEM_TYPES};
        if ((st = link_request(l, 0, req_types, sizeof req_types, KISS_HW_EXTENDED,
                               KISS_HW_EXT_GET_MODEM_TYPES, &f, c->timeout_ms)) != LINK_OK) {
            return link_status_to_exit(st);
        }
        fprintf(out, "Supported      ");
        const char *sep = "";
        for (size_t i = 2; i < f.len; i++) {
            fprintf(out, "%s%s", sep, type_name(f.data[i]));
            sep = ", ";
        }
        fputc('\n', out);
    }

    {
        char buf[32], call[16];
        int v;
        if ((st = get_value(l, KISS_HW_GET_PTT_CHANNEL, c->timeout_ms, &v)) != LINK_OK) {
            return link_status_to_exit(st);
        }
        values_format(SET_PTT, v, buf, sizeof buf);
        fprintf(out, "PTT            %s\n", buf);
        const uint8_t req[] = {KISS_HW_DIGI, KISS_HW_DIGI_GET_STATE};
        if ((st = link_request(l, 0, req, sizeof req, KISS_HW_DIGI, KISS_HW_DIGI_GET_STATE, &f,
                               c->timeout_ms)) != LINK_OK ||
            (st = digi_get_call(l, c->timeout_ms, call, sizeof call)) != LINK_OK) {
            return link_status_to_exit(st);
        }
        fprintf(out, "Digipeater     %s\n", call);
        if (f.len >= 3 && f.data[2] == 1 && strcmp(call, "none") == 0) {
            fprintf(out,
                    "Digipeater enabled, no callsign saved - running as a normal TNC\n");
        }
        bool bt_pres = false, bt_en = false, bt_conn = false;
        uint8_t bt_m = 0;
        if (bt_get_status(l, c->timeout_ms, &bt_pres, &bt_en, &bt_conn, &bt_m) == LINK_OK) {
            const char *st_str = !bt_pres ? "absent" :
                                 (!bt_en || bt_m == 0) ? "off" :
                                 (bt_m != 1) ? bt_mode_name(bt_m) :
                                 (bt_conn ? "connected" : "standby");
            fprintf(out, "Bluetooth      %s\n", st_str);
        }
    }
    return print_limits(l, c, out);
}

static void print_row(FILE *out, setting_id_t id, int raw, bool has, int asked)
{
    char buf[96];
    const char *name = values_name(id);
    values_format(id, raw, buf, sizeof buf);
    fprintf(out, strlen(name) >= 13 ? "  %s %s" : "  %-13s%s", name, buf);
    if (has && asked != raw) {
        values_format(id, asked, buf, sizeof buf);
        fprintf(out, "  <- asked %s", buf);
    }
    fputc('\n', out);
}

/* has/asked: values requested by `set` (all false for plain get); a differing result is marked. */
static void print_get(FILE *out, const int raw[SET_COUNT], const bool has[SET_COUNT],
                      const int asked[SET_COUNT], const char *digi_call)
{
    fprintf(out, "Modem\n");
    print_row(out, SET_MODEM, raw[SET_MODEM], has[SET_MODEM], asked[SET_MODEM]);
    if (raw[SET_M17_CAN] >= 0) {
        print_row(out, SET_M17_CAN, raw[SET_M17_CAN], has[SET_M17_CAN], asked[SET_M17_CAN]);
        print_row(out, SET_M17_TX_INVERT, raw[SET_M17_TX_INVERT], has[SET_M17_TX_INVERT],
                  asked[SET_M17_TX_INVERT]);
    }
    if (raw[SET_FX25] >= 0) {
        print_row(out, SET_FX25, raw[SET_FX25], has[SET_FX25], asked[SET_FX25]);
    }

    fprintf(out, "\nAudio\n");
    for (int id = SET_INPUT_GAIN; id <= SET_PTT; id++) {
        print_row(out, (setting_id_t)id, raw[id], has[id], asked[id]);
    }
    fprintf(out, "\nKISS parameters (port 0)\n");
    for (int id = SET_TXDELAY; id <= SET_DUPLEX; id++) {
        print_row(out, (setting_id_t)id, raw[id], has[id], asked[id]);
    }
    fprintf(out, "\nDigipeater\n  %-13s%s\n", "digi-call", digi_call);
}

int cmd_get(link_t *l, const cmd_ctx_t *c, FILE *out, bool verbose)
{
    int raw[SET_COUNT];
    bool has[SET_COUNT] = {false};
    int asked[SET_COUNT] = {0};
    char call[16];
    int rc = settings_read(l, c, raw);
    if (rc != DIGMO_EXIT_OK) {
        return rc;
    }
    int st = digi_get_call(l, c->timeout_ms, call, sizeof call);
    if (st != LINK_OK) {
        return link_status_to_exit(st);
    }
    print_get(out, raw, has, asked, call);
    if (verbose) {
        fputc('\n', out);
        return print_limits(l, c, out);
    }
    return DIGMO_EXIT_OK;
}

/* Hardware/modem SET; waits for the matching GET reply where the protocol sends one. */
static int send_hw_setting(link_t *l, const cmd_ctx_t *c, const setting_t *s)
{
    uint8_t req[3];
    size_t n = 0;
    uint8_t reply;
    int sub2 = -1;
    link_frame_t f;
    switch (s->id) {
    case SET_MODEM:
        req[n++] = KISS_HW_EXTENDED;
        req[n++] = KISS_HW_EXT_SET_MODEM_TYPE;
        req[n++] = (uint8_t)s->raw;
        reply = KISS_HW_EXTENDED;
        sub2 = KISS_HW_EXT_GET_MODEM_TYPE;
        break;
    case SET_INPUT_GAIN:
        req[n++] = KISS_HW_SET_INPUT_GAIN;
        req[n++] = (uint8_t)(s->raw >> 8);
        req[n++] = (uint8_t)s->raw;
        reply = KISS_HW_GET_INPUT_GAIN;
        break;
    case SET_OUTPUT_GAIN:
        req[n++] = KISS_HW_SET_OUTPUT_GAIN;
        req[n++] = (uint8_t)(s->raw >> 8);
        req[n++] = (uint8_t)s->raw;
        reply = KISS_HW_GET_OUTPUT_GAIN;
        break;
    case SET_INPUT_TWIST:
        req[n++] = KISS_HW_SET_INPUT_TWIST;
        req[n++] = (uint8_t)(int8_t)s->raw;
        reply = KISS_HW_GET_INPUT_TWIST;
        break;
    case SET_OUTPUT_TWIST:
        req[n++] = KISS_HW_SET_OUTPUT_TWIST;
        req[n++] = (uint8_t)s->raw;
        reply = KISS_HW_GET_OUTPUT_TWIST;
        break;
    case SET_PTT:
        req[n++] = KISS_HW_SET_PTT_CHANNEL;
        req[n++] = (uint8_t)s->raw;
        return link_send_hw(l, 0, req, n); /* no reply; settings_read shows the result */
    default: /* SET_PASSALL */
        req[n++] = KISS_HW_SET_PASSALL;
        req[n++] = (uint8_t)s->raw;
        reply = KISS_HW_GET_PASSALL;
        break;
    }
    return link_request(l, 0, req, n, reply, sub2, &f, c->timeout_ms);
}

int cmd_set(link_t *l, const cmd_ctx_t *c, FILE *out, int argc, char **argv)
{
    setting_t sets[MAX_SETS];
    char err[128];
    bool has[SET_COUNT] = {false};
    int asked[SET_COUNT] = {0};
    int raw[SET_COUNT];
    char digi[16];
    bool set_digi = false;
    bool set_digi_en = false, digi_en_val = false;
    bool set_bt_en = false, bt_en_val = false;
    int nsets = 0;

    if (argc < 1 || argc > MAX_SETS) {
        fprintf(out, "digmo: set needs 1..%d NAME=VALUE arguments\n", MAX_SETS);
        return DIGMO_EXIT_USAGE;
    }
    for (int i = 0; i < argc; i++) {
        if (strncmp(argv[i], "digi-call=", 10) == 0) {
            if (!parse_digi_call(argv[i] + 10, digi, sizeof digi, err, sizeof err)) {
                fprintf(out, "digmo: %s\n", err);
                return DIGMO_EXIT_USAGE;
            }
            set_digi = true;
        } else if (strncmp(argv[i], "digi=", 5) == 0) {
            const char *v = argv[i] + 5;
            if (is_word_nocase(v, "on") || strcmp(v, "1") == 0) {
                digi_en_val = true;
            } else if (is_word_nocase(v, "off") || strcmp(v, "0") == 0) {
                digi_en_val = false;
            } else {
                fprintf(out, "digmo: digi: expected on or off\n");
                return DIGMO_EXIT_USAGE;
            }
            set_digi_en = true;
        } else if (strncmp(argv[i], "bt=", 3) == 0) {
            const char *v = argv[i] + 3;
            if (is_word_nocase(v, "on") || strcmp(v, "1") == 0) {
                bt_en_val = true;
            } else if (is_word_nocase(v, "off") || strcmp(v, "0") == 0) {
                bt_en_val = false;
            } else {
                fprintf(out, "digmo: bt: expected on or off\n");
                return DIGMO_EXIT_USAGE;
            }
            set_bt_en = true;
        } else if (!values_parse_setting(argv[i], &sets[nsets], err, sizeof err)) {
            fprintf(out, "digmo: %s\n", err);
            return DIGMO_EXIT_USAGE;
        } else {
            nsets++;
        }
    }

    bool want_can = false, want_inv = false;
    int req_can = 0, req_inv = 0;

    for (int i = 0; i < nsets; i++) {
        const setting_t *s = &sets[i];
        int st;
        if (s->id == SET_M17_CAN) {
            want_can = true;
            req_can = s->raw;
            has[s->id] = true;
            asked[s->id] = s->raw;
            continue;
        }
        if (s->id == SET_M17_TX_INVERT) {
            want_inv = true;
            req_inv = s->raw;
            has[s->id] = true;
            asked[s->id] = s->raw;
            continue;
        }
        if (s->id == SET_FX25) {
            const uint8_t req[] = {KISS_HW_FX25, KISS_HW_FX25_SET, (uint8_t)s->raw};
            link_frame_t f;
            st = link_request(l, 0, req, sizeof req, KISS_HW_FX25, KISS_HW_FX25_GET, &f,
                              c->timeout_ms);
            if (st != LINK_OK) {
                return link_status_to_exit(st);
            }
            has[s->id] = true;
            asked[s->id] = s->raw;
            continue;
        }
        if (values_is_kiss_param(s->id)) {
            st = link_send_param(l, 0, (uint8_t)(s->id - SET_TXDELAY + 1), (uint8_t)s->raw);
        } else {
            st = send_hw_setting(l, c, s);
        }
        if (st != LINK_OK) {
            return link_status_to_exit(st);
        }
        has[s->id] = true;
        asked[s->id] = s->raw;
    }

    if (want_can || want_inv) {
        int cur_can = req_can, cur_inv = req_inv;
        if (!want_can || !want_inv) {
            int st = m17_get(l, c->timeout_ms, &cur_can, &cur_inv);
            if (st != LINK_OK) {
                return link_status_to_exit(st);
            }
            if (want_can) {
                cur_can = req_can;
            }
            if (want_inv) {
                cur_inv = req_inv;
            }
        }
        const uint8_t req[] = {KISS_HW_M17, KISS_HW_M17_SET, (uint8_t)cur_can, (uint8_t)cur_inv};
        link_frame_t f;
        int st = link_request(l, 0, req, sizeof req, KISS_HW_M17, KISS_HW_M17_GET, &f,
                              c->timeout_ms);
        if (st != LINK_OK) {
            return link_status_to_exit(st);
        }
    }

    if (set_digi) {
        /* Empty text clears the callsign. */
        uint8_t req[2 + sizeof digi];
        size_t n = strcmp(digi, "none") == 0 ? 0 : strlen(digi);
        link_frame_t f;
        req[0] = KISS_HW_DIGI;
        req[1] = KISS_HW_DIGI_SET_CALL;
        memcpy(&req[2], digi, n);
        int st = link_request(l, 0, req, 2 + n, KISS_HW_DIGI, KISS_HW_DIGI_SET_CALL, &f,
                              c->timeout_ms);
        if (st != LINK_OK) {
            return link_status_to_exit(st);
        }
        if (f.len < 3 || f.data[2] != 1) {
            fprintf(out, "digmo: digi-call: the modem rejected the callsign\n");
            return DIGMO_EXIT_USAGE;
        }
    }

    if (set_digi_en) {
        const uint8_t req[] = {KISS_HW_DIGI, KISS_HW_DIGI_SET_ENABLE, digi_en_val ? 1u : 0u};
        link_frame_t f;
        int st = link_request(l, 0, req, sizeof req, KISS_HW_DIGI, KISS_HW_DIGI_SET_ENABLE, &f,
                              c->timeout_ms);
        if (st != LINK_OK) {
            return link_status_to_exit(st);
        }
    }

    if (set_bt_en) {
        const uint8_t req[] = {KISS_HW_BT, KISS_HW_BT_SET_ENABLE, bt_en_val ? 1u : 0u};
        link_frame_t f;
        int st = link_request(l, 0, req, sizeof req, KISS_HW_BT, KISS_HW_BT_SET_ENABLE, &f,
                              c->timeout_ms);
        if (st != LINK_OK) {
            return link_status_to_exit(st);
        }
    }

    int rc = settings_read(l, c, raw);
    if (rc != DIGMO_EXIT_OK) {
        return rc;
    }
    int st = digi_get_call(l, c->timeout_ms, digi, sizeof digi);
    if (st != LINK_OK) {
        return link_status_to_exit(st);
    }
    print_get(out, raw, has, asked, digi);
    fprintf(out, "\nChanged in RAM only; run 'digmo save' to keep.\n");
    return DIGMO_EXIT_OK;
}

int cmd_save(link_t *l, const cmd_ctx_t *c, FILE *out)
{
    const uint8_t req[] = {KISS_HW_SAVE_EEPROM_SETTINGS};
    link_frame_t f;
    int st = link_request(l, 0, req, 1, KISS_HW_OK, KISS_HW_SAVE_EEPROM_SETTINGS, &f,
                          c->save_timeout_ms);
    if (st == LINK_INTR) {
        l->explained = true;
        fprintf(out, "interrupted; the modem saves on its own when the channel is idle\n");
        return DIGMO_EXIT_TIMEOUT;
    }
    if (st == LINK_TIMEOUT) {
        l->explained = true;
        if (diag_safe_hint(l, c, out)) {
            return DIGMO_EXIT_TIMEOUT;
        }
        fprintf(out, "digmo: no save confirmation within %d ms; the modem waits for an idle "
                     "channel (statistics id 52 save_errors counts failed writes, id 47 "
                     "hw_ops_dropped counts requests lost to a full queue)\n",
                c->save_timeout_ms);
        return DIGMO_EXIT_TIMEOUT;
    }
    if (st != LINK_OK) {
        return link_status_to_exit(st);
    }
    fprintf(out, "saved\n");
    return DIGMO_EXIT_OK;
}

int cmd_reset_rx(link_t *l, const cmd_ctx_t *c, FILE *out)
{
    const uint8_t req[] = {KISS_HW_RESET};
    int st = link_send_hw(l, 0, req, 1);
    (void)c;
    if (st != LINK_OK) {
        return link_status_to_exit(st);
    }
    fprintf(out, "receiver re-initialised\n");
    return DIGMO_EXIT_OK;
}

int cmd_bt(link_t *l, const cmd_ctx_t *c, FILE *out, bool bridge, uint8_t bridge_mode)
{
    if (!bridge) {
        bool pres = false, en = false, conn = false;
        uint8_t mode = 0;
        int st = bt_get_status(l, c->timeout_ms, &pres, &en, &conn, &mode);
        if (st != LINK_OK) {
            return link_status_to_exit(st);
        }
        fprintf(out, "present    %s\n", pres ? "yes" : "no");
        fprintf(out, "enabled    %s\n", en ? "yes" : "no");
        fprintf(out, "connected  %s\n", conn ? "yes" : "no");
        fprintf(out, "mode       %s\n", bt_mode_name(mode));
        return DIGMO_EXIT_OK;
    }

    const uint8_t req[] = {KISS_HW_BT, KISS_HW_BT_BRIDGE, bridge_mode};
    link_frame_t f;
    int st = link_request(l, 0, req, sizeof req, KISS_HW_BT, KISS_HW_BT_BRIDGE, &f, c->timeout_ms);
    if (st != LINK_OK) {
        return link_status_to_exit(st);
    }
    if (f.len < 4 || f.data[3] != 1) {
        fprintf(out, "digmo: bt bridge refused (BM78 absent or invalid mode)\n");
        return DIGMO_EXIT_USAGE;
    }
    fprintf(out,
            "Entering USB-CDC <-> UART bridge (%s mode, 115200 8N1%s).\n"
            "Launch Microchip UI Tool or isBTflash.exe on this COM port.\n"
            "Reset or power-cycle the board to exit bridge mode.\n",
            bt_mode_name(bridge_mode),
            bridge_mode == 1 ? ", RTS/CTS" : ", no flow control");
    return DIGMO_EXIT_OK;
}
