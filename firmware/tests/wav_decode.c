/* Decode a WAV recording with the modem receive chain (PC benchmark tool). */
#include "wav_decode.h"

#include <stdlib.h>
#include <string.h>

#include "afsk_demod.h"
#include "modem_rx.h"
#include "tnc2.h"

#define CHUNK 4096u

typedef struct {
    FILE *verbose;
    size_t good[MODEM_SPEED_COUNT], bad;
} ctx_t;

static const char *speed_tag(modem_speed_t speed)
{
    switch (speed) {
    case MODEM_SPEED_300:  return "300";
    case MODEM_SPEED_9600: return "9600";
    case MODEM_SPEED_M17:  return "m17";
    default:               return "1200";
    }
}

static void on_frame(void *vctx, modem_speed_t speed, const uint8_t *frame, size_t len,
                     bool fcs_ok)
{
    ctx_t *c = vctx;
    if (!fcs_ok) {
        c->bad++;
        return;
    }
    unsigned si = (unsigned)speed < MODEM_SPEED_COUNT ? (unsigned)speed : 0u;
    c->good[si]++;
    if (c->verbose != NULL) {
        char line[2048];
        const char *tag = speed_tag(speed);
        if (tnc2_format(frame, len, line, sizeof line) >= 0) {
            fprintf(c->verbose, "[%s] %s\n", tag, line);
        } else {
            fprintf(c->verbose, "[%s] <malformed AX.25 frame, %zu bytes>\n", tag, len);
        }
    }
}

static void on_dcd(void *vctx, bool on)
{
    (void)vctx;
    (void)on;
}

bool wav_decode_fs_supported(uint32_t fs)
{
    return fs >= 4u * 1200u && fs <= WAV_DECODE_MAX_FS;
}

size_t wav_decode_run(const wav_t *w, unsigned channel, modem_speed_t speed, FILE *verbose_out,
                      size_t *bad_out, size_t good_by_speed[MODEM_SPEED_COUNT])
{
    if (bad_out != NULL) {
        *bad_out = 0;
    }
    if (good_by_speed != NULL) {
        memset(good_by_speed, 0, MODEM_SPEED_COUNT * sizeof(size_t));
    }
    if (channel >= w->channels || !wav_decode_fs_supported(w->fs)) {
        return 0;
    }
    static modem_rx_t rx;
    ctx_t ctx;
    memset(&ctx, 0, sizeof ctx);
    ctx.verbose = verbose_out;
    modem_rx_cb_t cb = { on_frame, on_dcd, &ctx };
    modem_rx_init(&rx, (float)w->fs, speed, &cb);

    int16_t buf[CHUNK];
    for (size_t pos = 0; pos < w->frames;) {
        size_t n = w->frames - pos < CHUNK ? w->frames - pos : CHUNK;
        for (size_t i = 0; i < n; i++) {
            buf[i] = w->samples[(pos + i) * w->channels + channel];
        }
        modem_rx_process(&rx, buf, n);
        pos += n;
    }
    if (speed == MODEM_SPEED_M17) {
        /* Flush matched RRC filter + complete incremental Viterbi when WAV ends abruptly. */
        int16_t zeros[480];
        memset(zeros, 0, sizeof zeros);
        modem_rx_process(&rx, zeros, sizeof zeros / sizeof zeros[0]);
    }
    if (bad_out != NULL) {
        *bad_out = ctx.bad;
    }
    size_t total = 0;
    for (unsigned i = 0; i < MODEM_SPEED_COUNT; i++) {
        if (good_by_speed != NULL) {
            good_by_speed[i] = ctx.good[i];
        }
        total += ctx.good[i];
    }
    return total;
}
