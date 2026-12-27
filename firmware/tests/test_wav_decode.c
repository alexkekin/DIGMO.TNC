/* PC tests for the WAV reader, TNC2 formatter and wav_decode_run. */
#include "fsk9600_mod.h"
#include "hdlc.h"
#include "m17_mod.h"
#include "sim.h"
#include "test_util.h"
#include "tnc2.h"
#include "wav.h"
#include "wav_decode.h"

#include <string.h>

static void put_call(uint8_t *p, const char *call, uint8_t ssid_byte)
{
    size_t i = 0;
    for (; call[i] != '\0'; i++) {
        p[i] = (uint8_t)(call[i] << 1);
    }
    for (; i < 6; i++) {
        p[i] = (uint8_t)(' ' << 1);
    }
    p[6] = ssid_byte;
}

static void test_tnc2_format(void)
{
    uint8_t f[64];
    put_call(f + 0, "APRS", 0x60);
    put_call(f + 7, "N0CALL", 0x60 | (7u << 1));
    put_call(f + 14, "WIDE1", 0x60 | (1u << 1) | 0x80 | 0x01); /* SSID 1, H-bit, last */
    f[21] = 0x03;
    f[22] = 0xF0;
    memcpy(f + 23, "!test", 5);
    char out[128];
    int n = tnc2_format(f, 28, out, sizeof out);
    CHECK_EQ_INT(n, (int)strlen("N0CALL-7>APRS,WIDE1-1*:!test"));
    CHECK(strcmp(out, "N0CALL-7>APRS,WIDE1-1*:!test") == 0);

    /* no digipeaters, SSID 0 omitted, non-printable info byte */
    put_call(f + 7, "N0CALL", 0x60 | 0x01);
    f[16] = 'a';
    f[17] = 0x01;
    f[18] = 'b';
    n = tnc2_format(f, 14 + 2 + 3, out, sizeof out);
    CHECK(n > 0 && strcmp(out, "N0CALL>APRS:a<0x01>b") == 0);

    /* two digis, only the first repeated */
    uint8_t g[64];
    put_call(g + 0, "APRS", 0x60);
    put_call(g + 7, "N0CALL", 0x60);
    put_call(g + 14, "RELAY", 0x60 | 0x80);
    put_call(g + 21, "WIDE2", 0x60 | (2u << 1) | 0x01);
    g[28] = 0x03;
    g[29] = 0xF0;
    g[30] = 'x';
    n = tnc2_format(g, 31, out, sizeof out);
    CHECK(n > 0 && strcmp(out, "N0CALL>APRS,RELAY*,WIDE2-2:x") == 0);

    /* malformed: address field never terminates / too short */
    uint8_t h[14];
    memset(h, 0x40, sizeof h);
    CHECK_EQ_INT(tnc2_format(h, sizeof h, out, sizeof out), -1);
    CHECK_EQ_INT(tnc2_format(f, 10, out, sizeof out), -1);
}

static void test_wav_roundtrip(void)
{
    enum { N = 1000 };
    int16_t s[N * 2];
    for (int i = 0; i < N * 2; i++) {
        s[i] = (int16_t)(i * 37 - 30000);
    }
    CHECK_EQ_INT(wav_write("/tmp/rt.wav", 44100, 2, s, N), 0);
    wav_t w;
    CHECK_EQ_INT(wav_read("/tmp/rt.wav", &w), 0);
    CHECK_EQ_INT(w.fs, 44100);
    CHECK_EQ_INT(w.channels, 2);
    CHECK_EQ_INT(w.frames, N);
    CHECK(w.samples != NULL && memcmp(w.samples, s, sizeof s) == 0);
    wav_free(&w);

    wav_t bad;
    CHECK_EQ_INT(wav_read("/tmp/does_not_exist.wav", &bad), -1);
}

/* A LIST chunk of odd size (pad byte) before fmt/data must be skipped. */
static void test_wav_skips_chunks(void)
{
    static const uint8_t hdr[] = {
        'R', 'I', 'F', 'F', 0, 0, 0, 0, 'W', 'A', 'V', 'E',
        'L', 'I', 'S', 'T', 3, 0, 0, 0, 'a', 'b', 'c', 0, /* odd size + pad */
        'f', 'm', 't', ' ', 16, 0, 0, 0, 1, 0, 1, 0, 0x40, 0x1f, 0, 0, 0x80, 0x3e, 0, 0, 2, 0,
        16, 0,
        'd', 'a', 't', 'a', 4, 0, 0, 0, 1, 0, 0xff, 0x7f,
    };
    FILE *f = fopen("/tmp/chunks.wav", "wb");
    CHECK(f != NULL);
    if (f == NULL) {
        return;
    }
    fwrite(hdr, 1, sizeof hdr, f);
    fclose(f);
    wav_t w;
    CHECK_EQ_INT(wav_read("/tmp/chunks.wav", &w), 0);
    CHECK_EQ_INT(w.fs, 8000);
    CHECK_EQ_INT(w.channels, 1);
    CHECK_EQ_INT(w.frames, 2);
    CHECK(w.samples != NULL && w.samples[0] == 1 && w.samples[1] == 32767);
    wav_free(&w);

    /* non-16-bit is rejected: bits-per-sample low byte lives at offset 12+12+8+14 */
    uint8_t h8[sizeof hdr];
    memcpy(h8, hdr, sizeof hdr);
    h8[12 + 12 + 8 + 14] = 8;
    f = fopen("/tmp/b8.wav", "wb");
    CHECK(f != NULL);
    if (f != NULL) {
        fwrite(h8, 1, sizeof h8, f);
        fclose(f);
        CHECK_EQ_INT(wav_read("/tmp/b8.wav", &w), -1);
    }
}

#define NFR 10u
#define MAXS 1000000u

static void test_wav_decode_synthetic(void)
{
    static uint8_t fr[NFR][60];
    const uint8_t *fp[NFR];
    size_t lens[NFR];
    static int16_t mono[MAXS];
    static int16_t stereo[2u * MAXS];
    rng_seed(5);
    for (size_t i = 0; i < NFR; i++) {
        lens[i] = 30u + i;
        sim_random_frame(fr[i], lens[i]);
        fp[i] = fr[i];
    }
    sim_cfg_t c = SIM_CFG_DEFAULT(44100.0f);
    c.lead_samples = 4410;
    c.gap_samples = 4410;
    c.tail_samples = 4410;
    size_t n = sim_build(&c, fp, lens, NFR, mono, MAXS);
    CHECK(n < MAXS);
    for (size_t i = 0; i < n; i++) {
        stereo[2 * i] = mono[i];
        stereo[2 * i + 1] = 0;
    }
    CHECK_EQ_INT(wav_write("/tmp/x.wav", 44100, 2, stereo, n), 0);
    wav_t w;
    CHECK_EQ_INT(wav_read("/tmp/x.wav", &w), 0);
    size_t bad = 99;
    CHECK_EQ_INT(wav_decode_run(&w, 0, MODEM_SPEED_1200, NULL, &bad, NULL), NFR);
    CHECK_EQ_INT(bad, 0);
    CHECK_EQ_INT(wav_decode_run(&w, 1, MODEM_SPEED_1200, NULL, &bad, NULL), 0); /* silent channel */
    CHECK_EQ_INT(wav_decode_run(&w, 2, MODEM_SPEED_1200, NULL, NULL, NULL), 0); /* no such channel */
    CHECK(wav_decode_fs_supported(4800));
    CHECK(wav_decode_fs_supported(44100));
    CHECK(wav_decode_fs_supported(57600));
    CHECK(!wav_decode_fs_supported(4799));
    CHECK(!wav_decode_fs_supported(57601));
    CHECK(!wav_decode_fs_supported(96000));

    FILE *tmp = tmpfile();
    CHECK(tmp != NULL);
    if (tmp != NULL) {
        CHECK_EQ_INT(wav_decode_run(&w, 0, MODEM_SPEED_1200, tmp, NULL, NULL), NFR);
        rewind(tmp);
        char line[512];
        size_t lines = 0;
        while (fgets(line, sizeof line, tmp) != NULL) {
            lines++;
            CHECK(strchr(line, '>') != NULL);
        }
        CHECK_EQ_INT(lines, NFR);
        fclose(tmp);
    }
    wav_free(&w);
}

#define NMIX 5u

/* 5 frames at 1200 baud followed by 5 at 300 baud, each with 0.5 s of silence after it. */
static void test_wav_decode_mixed_speeds(void)
{
    static uint8_t fr[2u * NMIX][60];
    static int16_t sig[MAXS];
    rng_seed(9);
    size_t pos = 0;
    for (size_t i = 0; i < 2u * NMIX; i++) {
        size_t len = 30u + i;
        sim_random_frame(fr[i], len);
        const uint8_t *fp = fr[i];
        sim_cfg_t c = SIM_CFG_DEFAULT(48000.0f);
        if (i >= NMIX) {
            c = (sim_cfg_t)SIM_CFG_300(48000.0f);
        }
        c.tail_samples = 24000;
        pos += sim_build(&c, &fp, &len, 1, sig + pos, MAXS - pos);
    }
    CHECK(pos < MAXS);
    CHECK_EQ_INT(wav_write("/tmp/mix.wav", 48000, 1, sig, pos), 0);
    wav_t w;
    CHECK_EQ_INT(wav_read("/tmp/mix.wav", &w), 0);

    size_t by_speed[MODEM_SPEED_COUNT] = { 99, 99, 99, 99 };
    CHECK_EQ_INT(wav_decode_run(&w, 0, MODEM_SPEED_1200, NULL, NULL, by_speed), NMIX);
    CHECK_EQ_INT(by_speed[MODEM_SPEED_1200], NMIX);
    CHECK_EQ_INT(by_speed[MODEM_SPEED_300], 0);
    CHECK_EQ_INT(wav_decode_run(&w, 0, MODEM_SPEED_300, NULL, NULL, by_speed), NMIX);
    CHECK_EQ_INT(by_speed[MODEM_SPEED_1200], 0);
    CHECK_EQ_INT(by_speed[MODEM_SPEED_300], NMIX);

    FILE *tmp = tmpfile();
    CHECK(tmp != NULL);
    if (tmp != NULL) {
        CHECK_EQ_INT(wav_decode_run(&w, 0, MODEM_SPEED_1200, tmp, NULL, NULL), NMIX);
        CHECK_EQ_INT(wav_decode_run(&w, 0, MODEM_SPEED_300, tmp, NULL, NULL), NMIX);
        rewind(tmp);
        char line[512];
        size_t n1200 = 0, n300 = 0;
        while (fgets(line, sizeof line, tmp) != NULL) {
            if (strncmp(line, "[1200] ", 7) == 0) {
                n1200++;
            } else if (strncmp(line, "[300] ", 6) == 0) {
                n300++;
            }
        }
        CHECK_EQ_INT(n1200, NMIX);
        CHECK_EQ_INT(n300, NMIX);
        fclose(tmp);
    }
    wav_free(&w);
}

static void test_wav_decode_9600_and_m17(void)
{
    static int16_t sig[200000];
    uint8_t frame[40];
    put_call(frame + 0, "APRS", 0x60);
    put_call(frame + 7, "R3ABC", 0x60 | (9u << 1) | 0x01);
    frame[14] = 0x03;
    frame[15] = 0xF0;
    memcpy(frame + 16, "Hello 9600/M17!", 15);
    const size_t flen = 31u;

    /* 9600 G3RUH WAV */
    {
        uint8_t enc[256];
        size_t nbits = hdlc_tx_encode(frame, flen, 40u, 8u, enc, sizeof enc * 8u);
        CHECK(nbits > 0);
        fsk9600_mod_t mod;
        fsk9600_mod_init(&mod);
        fsk9600_mod_start(&mod, enc, nbits);
        size_t pos = 4800u;
        memset(sig, 0, pos * sizeof(int16_t));
        while (fsk9600_mod_busy(&mod) && pos + 48u < 200000u) {
            pos += fsk9600_mod_fill(&mod, sig + pos, 48u);
        }
        memset(sig + pos, 0, 4800u * sizeof(int16_t));
        pos += 4800u;
        CHECK_EQ_INT(wav_write("/tmp/test9600.wav", 48000, 1, sig, pos), 0);
        wav_t w;
        CHECK_EQ_INT(wav_read("/tmp/test9600.wav", &w), 0);
        size_t by_speed[MODEM_SPEED_COUNT] = { 0 };
        CHECK_EQ_INT(wav_decode_run(&w, 0, MODEM_SPEED_9600, NULL, NULL, by_speed), 1u);
        CHECK_EQ_INT(by_speed[MODEM_SPEED_9600], 1u);
        wav_free(&w);
    }

    /* M17 Packet WAV */
    {
        m17_mod_t mod;
        m17_mod_init(&mod);
        CHECK(m17_mod_start_ax25(&mod, frame, flen, 80u));
        size_t pos = 4800u;
        memset(sig, 0, pos * sizeof(int16_t));
        while (m17_mod_busy(&mod) && pos + 48u < 200000u) {
            pos += m17_mod_fill(&mod, sig + pos, 48u);
        }
        CHECK_EQ_INT(wav_write("/tmp/testm17.wav", 48000, 1, sig, pos), 0);
        wav_t w;
        CHECK_EQ_INT(wav_read("/tmp/testm17.wav", &w), 0);
        size_t by_speed[MODEM_SPEED_COUNT] = { 0 };
        CHECK_EQ_INT(wav_decode_run(&w, 0, MODEM_SPEED_M17, NULL, NULL, by_speed), 1u);
        CHECK_EQ_INT(by_speed[MODEM_SPEED_M17], 1u);
        wav_free(&w);
    }
}

int main(void)
{
    test_tnc2_format();
    test_wav_roundtrip();
    test_wav_skips_chunks();
    test_wav_decode_synthetic();
    test_wav_decode_mixed_speeds();
    test_wav_decode_9600_and_m17();
    return test_summary("test_wav_decode");
}
