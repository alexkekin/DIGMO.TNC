/* PC unit tests for `digmo flash`: a fake port serves the fake modem, after C7 01 the fake
   bootloader, and after RUN a fresh fake modem. */
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app_image.h"
#include "boot_proto.h"
#include "cmd_flash.h"
#include "digmo.h"
#include "fake_boot.h"
#include "fake_modem.h"
#include "interrupt.h"
#include "kiss_hw.h"
#include "test_util.h"

#define IMG_LEN 81156u /* not a multiple of 8: the last chunk is padded */

static const cmd_ctx_t CTX = {1000, 10000, 20000, 8000, 0};

typedef enum { PH_MODEM, PH_GONE_TO_BOOT, PH_BOOT, PH_GONE_TO_MODEM, PH_MODEM2 } phase_t;

static struct {
    phase_t ph;
    int gone_left;
    int gone_opens;      /* opens that fail while the module re-enumerates */
    bool boot_never;     /* the bootloader never shows up */
    int intr_at_write;   /* >0: Ctrl+C during that bootloader write call */
    int boot_write_calls;
    int opens, open_ok, closes;
    long slept_ms;
    fake_modem_t fm, fm2;
    transport_t *boot;
    struct {
        transport_t t; /* first member */
        transport_t *inner;
    } w;
} P;

static uint8_t g_region[APP_REGION_SIZE];
static uint8_t g_img[APP_REGION_SIZE + 1];
static char g_out[16384];
static char g_err[1024];
static int g_rc;

/* ---- wrapper transport: counts closes, injects Ctrl+C ---- */

static int w_write(transport_t *t, const uint8_t *b, size_t n)
{
    (void)t;
    if (P.w.inner == P.boot && P.intr_at_write > 0 && ++P.boot_write_calls == P.intr_at_write) {
        digmo_interrupted = 1;
    }
    return P.w.inner->write(P.w.inner, b, n);
}

static long w_read(transport_t *t, uint8_t *b, size_t m, int ms)
{
    (void)t;
    return P.w.inner->read(P.w.inner, b, m, ms);
}

static uint64_t w_now(transport_t *t)
{
    (void)t;
    return P.w.inner->now_ms(P.w.inner);
}

static void w_close(transport_t *t)
{
    (void)t;
    P.closes++;
}

static transport_t *port_open(void *ctx, char *err, size_t errlen)
{
    (void)ctx;
    P.opens++;
    if (P.ph == PH_MODEM && P.fm.boot_requested) {
        P.ph = PH_GONE_TO_BOOT;
        P.gone_left = P.gone_opens;
    }
    if (P.ph == PH_BOOT && fake_boot_stats()->runs > 0) {
        P.ph = PH_GONE_TO_MODEM;
        P.gone_left = P.gone_opens;
    }
    if (P.ph == PH_GONE_TO_BOOT || P.ph == PH_GONE_TO_MODEM) {
        if ((P.ph == PH_GONE_TO_BOOT && P.boot_never) || P.gone_left-- > 0) {
            snprintf(err, errlen, "cannot open FAKE: no such port");
            return NULL;
        }
        P.ph = P.ph == PH_GONE_TO_BOOT ? PH_BOOT : PH_MODEM2;
    }
    P.w.inner = P.ph == PH_MODEM ? &P.fm.t : P.ph == PH_BOOT ? P.boot : &P.fm2.t;
    P.open_ok++;
    return &P.w.t;
}

static void port_sleep(void *ctx, int ms)
{
    (void)ctx;
    P.slept_ms += ms;
}

static void setup(phase_t start)
{
    memset(&P, 0, sizeof P);
    fake_modem_init(&P.fm);
    fake_modem_init(&P.fm2);
    P.boot = fake_boot_open(g_region);
    P.w.t = (transport_t){w_write, w_read, w_now, w_close};
    P.ph = start;
    P.gone_opens = 3;
}

static void make_image(uint8_t *img, uint32_t length, uint32_t reset)
{
    for (uint32_t i = 0; i < length; i++) {
        img[i] = (uint8_t)(i * 7u + 3u);
    }
    uint32_t sp = 0x20008000u;
    memcpy(img, &sp, 4); /* little endian host */
    memcpy(img + 4, &reset, 4);
    app_desc_fill(img, length);
}

static void run_flash(const uint8_t *img, uint32_t len, bool tty)
{
    flash_port_t p = {port_open, port_sleep, NULL, tty};
    FILE *f = tmpfile();
    FILE *e = tmpfile();
    g_rc = cmd_flash(&p, img, len, &CTX, f, e);
    fflush(f);
    rewind(f);
    size_t n = fread(g_out, 1, sizeof g_out - 1, f);
    g_out[n] = 0;
    fflush(e);
    rewind(e);
    n = fread(g_err, 1, sizeof g_err - 1, e);
    g_err[n] = 0;
    fclose(e);
    fclose(f);
}

static int g_file_rc;
static uint32_t g_file_len;

static void check_file(const uint8_t *data, size_t n)
{
    const char *path = "test_cmd_flash.tmp.bin";
    FILE *f = fopen(path, "wb");
    CHECK(f != NULL);
    if (n) {
        CHECK(fwrite(data, 1, n, f) == n);
    }
    fclose(f);
    uint8_t *img = (uint8_t *)1;
    FILE *e = tmpfile();
    g_file_len = 0;
    g_file_rc = cmd_flash_file(path, &img, &g_file_len, e);
    fflush(e);
    rewind(e);
    size_t r = fread(g_err, 1, sizeof g_err - 1, e);
    g_err[r] = '\0';
    fclose(e);
    if (g_file_rc == DIGMO_EXIT_OK) {
        CHECK(img != NULL && g_file_len == n && memcmp(img, data, n) == 0);
    } else {
        CHECK(img == NULL);
    }
    free(img == (uint8_t *)1 ? NULL : img);
    remove(path);
}

/* ---- tests ---- */

static void test_flash_happy_path(void)
{
    setup(PH_MODEM);
    make_image(g_img, IMG_LEN, APP_BASE + 0x401u);
    run_flash(g_img, IMG_LEN, false);
    const fake_boot_stats_t *s = fake_boot_stats();
    CHECK(g_rc == DIGMO_EXIT_OK);
    CHECK(memcmp(g_region, g_img, IMG_LEN) == 0);
    CHECK(g_region[IMG_LEN] == 0xFF); /* padding of the last chunk */
    CHECK(fake_modem_count_sent(&P.fm, KISS_CMD_SETHW, KISS_HW_BOOT) == 1);
    CHECK(s->erases == 1 && s->runs == 1);
    CHECK(s->writes == 80); /* 78 chunks from 2048, then 1024 and 0 */
    CHECK(s->order[0] == 2048);
    /* the chunk holding the descriptor (offset 0x200) is the very last write */
    CHECK(s->writes >= 2 && s->order[s->writes - 2] == 1024 && s->order[s->writes - 1] == 0);
    CHECK(strstr(g_out, "Hardware       DIGMO.TNC") != NULL); /* info at the end */
    CHECK(strstr(g_out, "writing 100 % (81156 / 81156)") != NULL);
    CHECK(strchr(g_out, '\r') == NULL); /* not a tty: no progress redraws */
    CHECK(P.open_ok == P.closes);
}

static void test_flash_progress_tty(void)
{
    setup(PH_MODEM);
    make_image(g_img, IMG_LEN, APP_BASE + 0x401u);
    run_flash(g_img, IMG_LEN, true);
    CHECK(g_rc == DIGMO_EXIT_OK);
    CHECK(strstr(g_out, "\rwriting ") != NULL);
    CHECK(strstr(g_out, "writing 100 % (81156 / 81156)\n") != NULL);
}

static void test_flash_from_bootloader_after_abort(void)
{
    setup(PH_BOOT);
    memset(g_region, 0x11, 40000); /* an earlier update stopped half-way */
    make_image(g_img, IMG_LEN, APP_BASE + 0x401u);
    run_flash(g_img, IMG_LEN, false);
    CHECK(g_rc == DIGMO_EXIT_OK);
    CHECK(memcmp(g_region, g_img, IMG_LEN) == 0);
    CHECK(fake_modem_count_sent(&P.fm, KISS_CMD_SETHW, KISS_HW_BOOT) == 0);
    CHECK(P.fm.nsent == 0); /* the old firmware was never talked to */
    CHECK(fake_boot_stats()->runs == 1);
    CHECK(strstr(g_out, "Hardware       DIGMO.TNC") != NULL);
}

static void test_flash_c7_reply_lost(void)
{
    setup(PH_MODEM);
    P.fm.boot_silent = true;
    make_image(g_img, IMG_LEN, APP_BASE + 0x401u);
    run_flash(g_img, IMG_LEN, false);
    CHECK(g_rc == DIGMO_EXIT_OK);
    CHECK(memcmp(g_region, g_img, IMG_LEN) == 0);
    CHECK(fake_boot_stats()->runs == 1);
}

static void test_flash_bootloader_never_appears(void)
{
    setup(PH_MODEM);
    P.boot_never = true;
    make_image(g_img, IMG_LEN, APP_BASE + 0x401u);
    run_flash(g_img, IMG_LEN, false);
    CHECK(g_rc == DIGMO_EXIT_FLASH);
    CHECK(strstr(g_err, "bootloader did not appear") != NULL);
    CHECK(P.slept_ms >= 9000 && P.slept_ms <= 11000);
    CHECK(fake_boot_stats()->erases == 0);
}

static void test_flash_old_firmware_hint(void)
{
    setup(PH_MODEM);
    P.boot_never = true; /* firmware before 1.2.0: C7 01 does nothing useful */
    snprintf(P.fm.fw, sizeof P.fm.fw, "1.1.0");
    make_image(g_img, IMG_LEN, APP_BASE + 0x401u);
    run_flash(g_img, IMG_LEN, false);
    CHECK(g_rc == DIGMO_EXIT_FLASH);
    CHECK(strstr(g_err, "bootloader did not appear") != NULL);
    CHECK(strstr(g_err, "firmware 1.1.0") != NULL);
    CHECK(strstr(g_err, "1.2.0") != NULL);
    CHECK(strstr(g_err, "digmo_tnc_full.hex") != NULL);
    CHECK(strstr(g_err, "ROM DFU") != NULL);
}

static void test_flash_no_reply_hints(void)
{
    setup(PH_MODEM);
    P.fm.mute = true; /* neither a boot HELLO nor a KISS reply (e.g. digipeater mode) */
    make_image(g_img, IMG_LEN, APP_BASE + 0x401u);
    run_flash(g_img, IMG_LEN, false);
    CHECK(g_rc == DIGMO_EXIT_TIMEOUT);
    CHECK(strstr(g_err, "no reply from the modem or the bootloader") != NULL);
    CHECK(strstr(g_err, "JP2") != NULL);
    CHECK(strstr(g_err, "power") != NULL);
    CHECK(strstr(g_err, "PC13") != NULL);
    CHECK(strstr(g_err, "digmo_tnc_full") == NULL); /* the modem never answered: no version hint */
    CHECK(fake_boot_stats()->erases == 0);
}

static void test_flash_verify_mismatch(void)
{
    setup(PH_MODEM);
    fake_boot_corrupt_at(5000);
    make_image(g_img, IMG_LEN, APP_BASE + 0x401u);
    run_flash(g_img, IMG_LEN, false);
    CHECK(g_rc == DIGMO_EXIT_FLASH);
    CHECK(strstr(g_err, "verify") != NULL);
    CHECK(fake_boot_stats()->runs == 0);
}

static void test_flash_program_fails(void)
{
    setup(PH_MODEM);
    fake_boot_fail_program(true);
    make_image(g_img, IMG_LEN, APP_BASE + 0x401u);
    run_flash(g_img, IMG_LEN, false);
    CHECK(g_rc == DIGMO_EXIT_FLASH);
    CHECK(strstr(g_err, "flash error") != NULL);
    CHECK(fake_boot_stats()->writes == 1);
    CHECK(fake_boot_stats()->runs == 0);
}

static void test_flash_write_timeout_aborts(void)
{
    setup(PH_MODEM);
    fake_boot_drop_after_writes(3);
    make_image(g_img, IMG_LEN, APP_BASE + 0x401u);
    run_flash(g_img, IMG_LEN, false);
    CHECK(g_rc == DIGMO_EXIT_FLASH);
    CHECK(fake_boot_stats()->writes == 3); /* the 4th (offset 5120) is never answered */
    CHECK(strstr(g_err, "write at offset 5120: no reply from the bootloader") != NULL);
    CHECK(strstr(g_err, "offset 6144") == NULL); /* aborted, not continued */
    CHECK(fake_boot_stats()->runs == 0);
    CHECK(strstr(g_err, "run digmo flash again") != NULL);
}

static void test_flash_interrupted(void)
{
    setup(PH_MODEM);
    P.intr_at_write = 10;
    make_image(g_img, IMG_LEN, APP_BASE + 0x401u);
    run_flash(g_img, IMG_LEN, false);
    CHECK(g_rc == DIGMO_EXIT_TIMEOUT);
    CHECK(strstr(g_err, "interrupted: the module waits in the bootloader; run digmo flash again") !=
          NULL);
    CHECK(fake_boot_stats()->runs == 0);
    CHECK(P.open_ok == P.closes);
}

static void test_flash_bad_hello(void)
{
    setup(PH_BOOT);
    make_image(g_img, IMG_LEN, APP_BASE + 0x401u);
    /* the image is bigger than the region the bootloader reports */
    run_flash(g_img, APP_REGION_SIZE + 8u, false);
    CHECK(g_rc == DIGMO_EXIT_FLASH);
    CHECK(fake_boot_stats()->erases == 0);
}

static void test_flash_file_ok(void)
{
    make_image(g_img, IMG_LEN, APP_BASE + 0x401u);
    check_file(g_img, IMG_LEN);
    CHECK(g_file_rc == DIGMO_EXIT_OK);
}

/* A realistic image linked for 0x08000000 (a pre-bootloader build or the combined image): no
   descriptor at 0x200 (APP_NO_DESC comes first), reset vector 0x080001xx. */
static void test_flash_rejects_wrong_base(void)
{
    for (uint32_t i = 0; i < IMG_LEN; i++) {
        g_img[i] = (uint8_t)(i * 13u + 5u);
    }
    uint32_t sp = 0x20008000u, reset = 0x080001C5u;
    memcpy(g_img, &sp, 4);
    memcpy(g_img + 4, &reset, 4);
    check_file(g_img, IMG_LEN);
    CHECK(g_file_rc == DIGMO_EXIT_FILE);
    CHECK(strstr(g_err, "no image descriptor") != NULL);
    CHECK(strstr(g_err, "linked for 0x08000000") != NULL);

    /* the same with a descriptor (only the vectors are wrong) */
    make_image(g_img, IMG_LEN, 0x08000101u);
    check_file(g_img, IMG_LEN);
    CHECK(g_file_rc == DIGMO_EXIT_FILE);
    CHECK(strstr(g_err, "linked for 0x08000000") != NULL);

    /* an application image with a bad CRC gets no such hint */
    make_image(g_img, IMG_LEN, APP_BASE + 0x401u);
    g_img[3000] ^= 1;
    check_file(g_img, IMG_LEN);
    CHECK(strstr(g_err, "linked for 0x08000000") == NULL);

    /* bigger than the application region and linked low (e.g. a full image with padding) */
    memset(g_img, 0x5A, APP_REGION_SIZE + 1u);
    memcpy(g_img, &sp, 4);
    memcpy(g_img + 4, &reset, 4);
    check_file(g_img, APP_REGION_SIZE + 1u);
    CHECK(g_file_rc == DIGMO_EXIT_FILE);
    CHECK(strstr(g_err, "too big") != NULL);
    CHECK(strstr(g_err, "linked for 0x08000000") != NULL);
}

static void test_flash_rejects_bad_crc(void)
{
    make_image(g_img, IMG_LEN, APP_BASE + 0x401u);
    g_img[3000] ^= 1;
    check_file(g_img, IMG_LEN);
    CHECK(g_file_rc == DIGMO_EXIT_FILE);
    CHECK(strstr(g_err, "CRC") != NULL);
}

static void test_flash_rejects_oversize_and_empty(void)
{
    make_image(g_img, IMG_LEN, APP_BASE + 0x401u);
    check_file(g_img, APP_REGION_SIZE + 1u);
    CHECK(g_file_rc == DIGMO_EXIT_FILE);
    CHECK(strstr(g_err, "too big") != NULL);
    check_file(g_img, 0);
    CHECK(g_file_rc == DIGMO_EXIT_FILE);
    CHECK(strstr(g_err, "empty") != NULL);

    uint8_t *img = NULL;
    uint32_t len = 0;
    FILE *e = tmpfile();
    CHECK(cmd_flash_file("no/such/file.bin", &img, &len, e) == DIGMO_EXIT_FILE);
    CHECK(img == NULL);
    fclose(e);
}

int main(void)
{
    test_flash_happy_path();
    test_flash_progress_tty();
    test_flash_from_bootloader_after_abort();
    test_flash_c7_reply_lost();
    test_flash_bootloader_never_appears();
    test_flash_old_firmware_hint();
    test_flash_no_reply_hints();
    test_flash_verify_mismatch();
    test_flash_program_fails();
    test_flash_write_timeout_aborts();
    test_flash_interrupted();
    test_flash_bad_hello();
    test_flash_file_ok();
    test_flash_rejects_wrong_base();
    test_flash_rejects_bad_crc();
    test_flash_rejects_oversize_and_empty();
    if (g_failures) {
        printf("%d failure(s)\n", g_failures);
        return 1;
    }
    printf("test_cmd_flash: OK\n");
    return 0;
}
