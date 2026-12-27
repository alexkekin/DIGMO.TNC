/* wav_decode [-v] [-c channel] file.wav : decode AFSK 1200 and 300 baud from a recording.
 * Output: with -v one TNC2 line per good frame prefixed "[1200] " or "[300] ", then
 * "decoded 1200: <A> 300: <B>" and the last line "decoded <N> frames" (N = A + B, good-FCS
 * frames; the last line is parsed by tools/bench/bench.sh). Exit 0, 1 on read error or
 * unsupported sample rate, 2 on usage error. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "afsk_demod.h"
#include "wav.h"
#include "wav_decode.h"

int main(int argc, char **argv)
{
    int verbose = 0;
    unsigned channel = 0;
    modem_speed_t speed = MODEM_SPEED_1200;
    const char *path = NULL;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-v") == 0) {
            verbose = 1;
        } else if (strcmp(argv[i], "-c") == 0 && i + 1 < argc) {
            channel = (unsigned)strtoul(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "-b") == 0 && i + 1 < argc) {
            const char *b = argv[++i];
            if (strcmp(b, "1200") == 0) {
                speed = MODEM_SPEED_1200;
            } else if (strcmp(b, "300") == 0) {
                speed = MODEM_SPEED_300;
            } else if (strcmp(b, "9600") == 0) {
                speed = MODEM_SPEED_9600;
            } else if (strcmp(b, "m17") == 0 || strcmp(b, "M17") == 0) {
                speed = MODEM_SPEED_M17;
            } else {
                path = NULL;
                break;
            }
        } else if (argv[i][0] != '-' && path == NULL) {
            path = argv[i];
        } else {
            path = NULL;
            break;
        }
    }
    if (path == NULL) {
        fprintf(stderr, "usage: %s [-v] [-c channel] [-b 1200|300|9600|m17] file.wav\n", argv[0]);
        return 2;
    }
    wav_t w;
    if (wav_read(path, &w) != 0) {
        fprintf(stderr, "%s: cannot read 16-bit PCM WAV\n", path);
        return 1;
    }
    if (channel >= w.channels) {
        fprintf(stderr, "%s: no channel %u (file has %u)\n", path, channel, (unsigned)w.channels);
        wav_free(&w);
        return 1;
    }
    if (!wav_decode_fs_supported(w.fs)) {
        fprintf(stderr, "%s: unsupported sample rate %u Hz (need %u..%u)\n", path, (unsigned)w.fs,
                4u * 1200u, (unsigned)WAV_DECODE_MAX_FS);
        wav_free(&w);
        return 1;
    }
    size_t by_speed[MODEM_SPEED_COUNT];
    size_t n = wav_decode_run(&w, channel, speed, verbose ? stdout : NULL, NULL, by_speed);
    if (speed == MODEM_SPEED_9600) {
        printf("decoded 9600: %zu\n", by_speed[MODEM_SPEED_9600]);
    } else if (speed == MODEM_SPEED_M17) {
        printf("decoded m17: %zu\n", by_speed[MODEM_SPEED_M17]);
    } else {
        printf("decoded 1200: %zu 300: %zu\n", by_speed[MODEM_SPEED_1200],
               by_speed[MODEM_SPEED_300]);
    }
    printf("decoded %zu frames\n", n);
    wav_free(&w);
    return 0;
}
