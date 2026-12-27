#include "cmd_flash.h"

#include <stdlib.h>
#include <string.h>

#include "app_image.h"
#include "boot_link.h"
#include "boot_proto.h"
#include "cmd_settings.h"
#include "device.h"
#include "digmo.h"
#include "interrupt.h"
#include "kiss_hw.h"
#include "link.h"

#define FLASH_FIRST_OFFSET 2048u /* page 0 (vectors and descriptor) is written last */

static const char MSG_IN_BOOT[] = "the module waits in the bootloader; run digmo flash again";

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

/* Reset vector in the bootloader's 16 KB: linked for 0x08000000 (a build without the bootloader
   or the combined image digmo_tnc_full.*), whatever else the image check says. */
static bool linked_low(const uint8_t *buf, size_t n)
{
    uint32_t reset = n >= 8u ? rd32(buf + 4) & ~1u : 0u;
    return reset >= 0x08000000u && reset < APP_BASE;
}

static void hint_linked_low(const char *path, FILE *err)
{
    fprintf(err,
            "digmo: %s is linked for 0x08000000: a build without the bootloader or the combined "
            "image (digmo_tnc_full.*, for the one-time ROM DFU flash); use the application image "
            "build/<preset>/digmo_tnc.bin\n",
            path);
}

static const char *check_name(app_check_t r)
{
    switch (r) {
    case APP_OK:          return "ok";
    case APP_NO_DESC:     return "no image descriptor at offset 0x200";
    case APP_BAD_LENGTH:  return "bad length in the image descriptor";
    case APP_BAD_CRC:     return "CRC mismatch";
    case APP_BAD_VECTORS: return "bad stack pointer or reset vector";
    default:              return "unknown error";
    }
}

static const char *status_name(uint8_t st)
{
    switch (st) {
    case BOOT_ST_OK:      return "ok";
    case BOOT_ST_FRAME:   return "frame error";
    case BOOT_ST_RANGE:   return "out of range";
    case BOOT_ST_FLASH:   return "flash error";
    case BOOT_ST_INVALID: return "invalid image";
    case BOOT_ST_UNKNOWN: return "unknown command";
    default:              return "unknown status";
    }
}

int cmd_flash_file(const char *path, uint8_t **img, uint32_t *len, FILE *err)
{
    *img = NULL;
    *len = 0;
    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        fprintf(err, "digmo: cannot read %s\n", path);
        return DIGMO_EXIT_FILE;
    }
    uint8_t *buf = malloc(APP_REGION_SIZE + 1u);
    if (buf == NULL) {
        fclose(f);
        fputs("digmo: out of memory\n", err);
        return DIGMO_EXIT_FILE;
    }
    size_t n = fread(buf, 1, APP_REGION_SIZE + 1u, f);
    int rerr = ferror(f);
    fclose(f);
    if (rerr) {
        fprintf(err, "digmo: cannot read %s\n", path);
        free(buf);
        return DIGMO_EXIT_FILE;
    }
    if (n == 0) {
        fprintf(err, "digmo: %s is empty\n", path);
        free(buf);
        return DIGMO_EXIT_FILE;
    }
    if (n > APP_REGION_SIZE) {
        fprintf(err, "digmo: %s is too big (more than %u bytes)\n", path, (unsigned)APP_REGION_SIZE);
        if (linked_low(buf, n)) {
            hint_linked_low(path, err);
        }
        free(buf);
        return DIGMO_EXIT_FILE;
    }
    app_check_t r = app_image_check(buf, (uint32_t)n, APP_BASE);
    if (r != APP_OK) {
        fprintf(err, "digmo: %s is not a DIGMO application image: %s\n", path, check_name(r));
        if (linked_low(buf, n)) {
            hint_linked_low(path, err);
        }
        free(buf);
        return DIGMO_EXIT_FILE;
    }
    uint32_t dlen = rd32(buf + APP_DESC_OFFSET + 4u);
    if (dlen != n) {
        fprintf(err, "digmo: %s has %u bytes, its descriptor says %u\n", path, (unsigned)n,
                (unsigned)dlen);
        free(buf);
        return DIGMO_EXIT_FILE;
    }
    *img = buf;
    *len = (uint32_t)n;
    return DIGMO_EXIT_OK;
}

/* ---- session helpers ---- */

typedef struct {
    flash_port_t *p;
    FILE *out;
    FILE *ef; /* failures and interruptions */
    long elapsed_ms; /* of the current wait */
    bool mid_line;   /* a tty progress line is open: end it before a message */
    char fw[32];     /* firmware version the modem reported before C7 ("" = not asked) */
} flash_t;

static void end_line(flash_t *f)
{
    if (f->mid_line) {
        fputc('\n', f->out);
        f->mid_line = false;
    }
}

static void close_t(transport_t **t)
{
    if (*t != NULL) {
        (*t)->close(*t);
        *t = NULL;
    }
}

static int interrupted(FILE *out, const char *why)
{
    fprintf(out, "digmo: interrupted%s%s\n", why ? ": " : "", why ? why : "");
    return DIGMO_EXIT_TIMEOUT;
}

/* Opens the port and asks HELLO; LINK_OK leaves the port open in *t. Counts the time spent in
   the attempt (transport clock) into f->elapsed_ms. */
static int try_hello(flash_t *f, transport_t **t, boot_hello_t *h)
{
    char err[160];
    *t = f->p->open(f->p->ctx, err, sizeof err);
    if (*t == NULL) {
        return LINK_IO;
    }
    uint64_t t0 = (*t)->now_ms(*t);
    int st = boot_hello(*t, h, FLASH_HELLO_TIMEOUT_MS);
    f->elapsed_ms += (long)((*t)->now_ms(*t) - t0);
    if (st != LINK_OK) {
        close_t(t);
    }
    return st;
}

/* Waits up to FLASH_APPEAR_MS for the bootloader; DIGMO_EXIT_OK with the port open in *t. */
static int wait_bootloader(flash_t *f, transport_t **t, boot_hello_t *h)
{
    f->elapsed_ms = 0;
    for (;;) {
        if (digmo_interrupted) {
            return interrupted(f->ef, MSG_IN_BOOT);
        }
        int st = try_hello(f, t, h);
        if (st == LINK_OK) {
            return DIGMO_EXIT_OK;
        }
        if (st == LINK_INTR) {
            return interrupted(f->ef, MSG_IN_BOOT);
        }
        if (f->elapsed_ms >= FLASH_APPEAR_MS) {
            fputs("digmo: the bootloader did not appear\n", f->ef);
            if (f->fw[0] != '\0') {
                fprintf(f->ef,
                        "digmo: the modem reported firmware %s; firmware older than 1.2.0 has no "
                        "bootloader: flash digmo_tnc_full.hex once through the ROM DFU (README, "
                        "\"Flashing and the USB bootloader\")\n",
                        f->fw);
            }
            return DIGMO_EXIT_FLASH;
        }
        f->p->sleep_ms(f->p->ctx, FLASH_POLL_MS);
        f->elapsed_ms += FLASH_POLL_MS;
    }
}

/* Talks to the running firmware: identity check, then C7 01. Closes the port. */
static int enter_bootloader(flash_t *f, transport_t **t, const cmd_ctx_t *c)
{
    link_t l;
    device_info_t dev;
    link_init(&l, *t, NULL);
    /* err NULL: a firmware version other than digmo's is the normal case before an update. */
    int rc = device_check(&l, &dev, c->timeout_ms, NULL, NULL);
    if (rc != DIGMO_EXIT_OK) {
        close_t(t);
        if (digmo_interrupted) {
            return interrupted(f->ef, NULL);
        }
        if (rc == DIGMO_EXIT_NOT_DIGMO) {
            fprintf(f->ef, "digmo: the device is not a DIGMO.TNC (hardware \"%s\")\n", dev.hw);
        } else if (rc == DIGMO_EXIT_TIMEOUT) {
            fputs("digmo: no reply from the modem or the bootloader\n"
                  "digmo: in digipeater mode (jumper JP2 closed) the modem ignores the host: "
                  "remove the jumper and power-cycle the module; or hold the PC13 button while "
                  "plugging in USB to start the bootloader\n",
                  f->ef);
        } else if (rc == DIGMO_EXIT_PORT) {
            fputs("digmo: lost the port (I/O error)\n", f->ef);
        }
        return rc;
    }
    fprintf(f->out, "modem: firmware %s, entering the bootloader\n", dev.fw);
    snprintf(f->fw, sizeof f->fw, "%s", dev.fw);
    const uint8_t req[] = {KISS_HW_BOOT, KISS_HW_BOOT_ENTER};
    int st = link_send_hw(&l, 0, req, sizeof req);
    if (st == LINK_OK) {
        link_frame_t fr;
        /* The reply may be lost in the reset: its absence is not an error. */
        st = link_wait_hw(&l, 0, KISS_HW_BOOT, KISS_HW_BOOT_ENTER, &fr, FLASH_C7_WAIT_MS);
    }
    close_t(t);
    if (st == LINK_INTR) {
        return interrupted(f->ef, "the module may be in the bootloader; run digmo flash again");
    }
    return DIGMO_EXIT_OK;
}

/* LINK_* of a bootloader request plus its status -> exit code, with a message. */
static int boot_fail(flash_t *f, const char *what, int st, uint8_t status)
{
    end_line(f);
    if (st == LINK_INTR) {
        return interrupted(f->ef, MSG_IN_BOOT);
    }
    if (st == LINK_OK) {
        fprintf(f->ef, "digmo: %s refused: %s; %s\n", what, status_name(status), MSG_IN_BOOT);
    } else {
        fprintf(f->ef, "digmo: %s: %s; %s\n", what,
                st == LINK_TIMEOUT ? "no reply from the bootloader" : "I/O error", MSG_IN_BOOT);
    }
    return DIGMO_EXIT_FLASH;
}

static void progress(flash_t *f, uint32_t done, uint32_t total)
{
    if (f->p->tty) {
        fprintf(f->out, "\rwriting %3u %% (%u / %u)", (unsigned)((uint64_t)done * 100u / total),
                (unsigned)done, (unsigned)total);
        fflush(f->out);
        f->mid_line = true;
    }
}

static int write_chunk(flash_t *f, transport_t *t, const uint8_t *img, uint32_t len,
                       uint32_t off, const cmd_ctx_t *c, uint32_t *done)
{
    uint8_t buf[BOOT_WRITE_MAX];
    uint32_t n = len - off < BOOT_WRITE_MAX ? len - off : BOOT_WRITE_MAX;
    uint32_t padded = (n + 7u) & ~7u;
    memcpy(buf, img + off, n);
    memset(buf + n, 0xFF, padded - n);
    uint8_t status = 0xFF;
    int st = boot_write(t, off, buf, padded, c->timeout_ms, &status);
    if (st != LINK_OK || status != BOOT_ST_OK) {
        char what[48];
        snprintf(what, sizeof what, "write at offset %u", (unsigned)off);
        return boot_fail(f, what, st, status);
    }
    *done += n;
    progress(f, *done, len);
    return DIGMO_EXIT_OK;
}

/* Erase, write, verify and run over an open bootloader port. */
static int program(flash_t *f, transport_t *t, const boot_hello_t *h, const uint8_t *img,
                   uint32_t len, const cmd_ctx_t *c)
{
    fprintf(f->out, "bootloader %s\n", h->version);
    if (h->app_base != APP_BASE) {
        fprintf(f->ef, "digmo: the bootloader expects images at 0x%08X, this one is for 0x%08X\n",
                (unsigned)h->app_base, (unsigned)APP_BASE);
        return DIGMO_EXIT_FLASH;
    }
    if (h->region < len) {
        fprintf(f->ef, "digmo: the image (%u bytes) does not fit the bootloader's region (%u)\n",
                (unsigned)len, (unsigned)h->region);
        return DIGMO_EXIT_FLASH;
    }

    uint8_t status = 0xFF;
    fputs("erasing\n", f->out);
    int st = boot_erase(t, len, BOOT_LINK_ERASE_TIMEOUT_MS, &status);
    if (st != LINK_OK || status != BOOT_ST_OK) {
        return boot_fail(f, "erase", st, status);
    }

    uint32_t done = 0;
    if (!f->p->tty) {
        fprintf(f->out, "writing %u bytes\n", (unsigned)len);
    }
    progress(f, 0, len);
    /* Page 0 (vectors, descriptor) last, in descending order: the chunk holding the descriptor
       (offset 0x200) is the very last write, so an interrupted update never leaves a
       valid-looking image. */
    for (uint32_t off = FLASH_FIRST_OFFSET; off < len; off += BOOT_WRITE_MAX) {
        int rc = write_chunk(f, t, img, len, off, c, &done);
        if (rc != DIGMO_EXIT_OK) {
            return rc;
        }
    }
    uint32_t first_end = len < FLASH_FIRST_OFFSET ? len : FLASH_FIRST_OFFSET;
    for (uint32_t k = (first_end + BOOT_WRITE_MAX - 1u) / BOOT_WRITE_MAX; k-- > 0u;) {
        int rc = write_chunk(f, t, img, len, k * BOOT_WRITE_MAX, c, &done);
        if (rc != DIGMO_EXIT_OK) {
            return rc;
        }
    }
    f->mid_line = false;
    fprintf(f->out, "%swriting 100 %% (%u / %u)\n", f->p->tty ? "\r" : "", (unsigned)len,
            (unsigned)len);

    uint32_t vlen = 0, vcrc = 0;
    status = 0xFF;
    st = boot_verify(t, &vlen, &vcrc, c->timeout_ms, &status);
    if (st != LINK_OK || status != BOOT_ST_OK) {
        return boot_fail(f, "verify", st, status);
    }
    uint32_t flen = rd32(img + APP_DESC_OFFSET + 4u), fcrc = rd32(img + APP_DESC_OFFSET + 8u);
    if (vlen != flen || vcrc != fcrc) {
        fprintf(f->ef,
                "digmo: verify failed: flash has length %u CRC 0x%08X, the file %u CRC 0x%08X; %s\n",
                (unsigned)vlen, (unsigned)vcrc, (unsigned)flen, (unsigned)fcrc, MSG_IN_BOOT);
        return DIGMO_EXIT_FLASH;
    }
    fprintf(f->out, "verify ok (CRC 0x%08X)\n", (unsigned)vcrc);

    status = 0xFF;
    st = boot_run(t, c->timeout_ms, &status);
    if (st == LINK_INTR) {
        return interrupted(f->ef, "the new firmware is written and verified");
    }
    if (st == LINK_OK && status != BOOT_ST_OK) {
        return boot_fail(f, "run", st, status);
    }
    /* No reply to RUN (lost in the reset): the image is verified, wait for the modem anyway. */
    fputs("starting the new firmware\n", f->out);
    return DIGMO_EXIT_OK;
}

/* Waits up to FLASH_APPEAR_MS for the modem, then prints info. */
static int wait_modem_info(flash_t *f, const cmd_ctx_t *c)
{
    f->elapsed_ms = 0;
    for (;;) {
        if (digmo_interrupted) {
            return interrupted(f->ef, "the new firmware is written and verified");
        }
        char err[160];
        transport_t *t = f->p->open(f->p->ctx, err, sizeof err);
        if (t != NULL) {
            link_t l;
            device_info_t dev;
            link_init(&l, t, NULL);
            uint64_t t0 = t->now_ms(t);
            int rc = device_check(&l, &dev, c->timeout_ms, NULL, NULL);
            f->elapsed_ms += (long)(t->now_ms(t) - t0);
            if (rc == DIGMO_EXIT_OK) {
                fputs("\n", f->out);
                rc = cmd_info(&l, c, f->out);
                close_t(&t);
                return rc;
            }
            close_t(&t);
        }
        if (f->elapsed_ms >= FLASH_APPEAR_MS) {
            fputs("digmo: the modem did not come back after the update; check it with digmo info\n",
                  f->ef);
            return DIGMO_EXIT_FLASH;
        }
        f->p->sleep_ms(f->p->ctx, FLASH_POLL_MS);
        f->elapsed_ms += FLASH_POLL_MS;
    }
}

int cmd_flash(flash_port_t *p, const uint8_t *img, uint32_t len, const cmd_ctx_t *c, FILE *out, FILE *ef)
{
    flash_t f = {p, out, ef, 0, false, ""};
    char err[160];
    transport_t *t = p->open(p->ctx, err, sizeof err);
    if (t == NULL) {
        fprintf(ef, "digmo: %s\n", err);
        return DIGMO_EXIT_PORT;
    }

    boot_hello_t h;
    int st = boot_hello(t, &h, FLASH_HELLO_TIMEOUT_MS);
    if (st == LINK_INTR) {
        close_t(&t);
        return interrupted(ef, NULL);
    }
    if (st != LINK_OK) {
        int rc = enter_bootloader(&f, &t, c);
        if (rc != DIGMO_EXIT_OK) {
            return rc;
        }
        rc = wait_bootloader(&f, &t, &h);
        if (rc != DIGMO_EXIT_OK) {
            return rc;
        }
    }

    int rc = program(&f, t, &h, img, len, c);
    close_t(&t);
    if (rc != DIGMO_EXIT_OK) {
        return rc;
    }
    return wait_modem_info(&f, c);
}
