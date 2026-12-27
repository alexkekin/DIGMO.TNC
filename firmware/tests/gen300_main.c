/* gen300 -o out.wav -n <frames> -f <offset_hz> -s <sigma> [-r fs] [-seed S]
 * Test-file generator (PC only): writes a 16-bit mono PCM WAV of 300-baud AFSK frames
 * (tones 1600/1800 Hz plus the tuning offset, mark amplitude 16000 int16 counts, 30 flags
 * before each frame, 0.2 s of silence first and 0.5 s after every frame). Frames are valid
 * AX.25 UI frames with random callsigns and 4..100 information bytes, so both this
 * decoder and Dire Wolf (atest -B 300) can decode and print them. sigma is the standard
 * deviation of the added Gaussian noise in int16 counts at the output sample rate; the
 * output saturates at int16. Defaults: fs 48000, seed 1. Frame contents come from a fixed
 * generator (identical on every run); -seed changes the noise. Prints the frame count. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sim.h"
#include "test_util.h"
#include "wav.h"

#define MIN_INFO 4u
#define MAX_FRAME 120u

static int usage(const char *prog)
{
    fprintf(stderr, "usage: %s -o out.wav -n <frames> -f <offset_hz> -s <sigma> [-r fs] [-seed S]\n",
            prog);
    return 2;
}

int main(int argc, char **argv)
{
    const char *out = NULL;
    long n = -1;
    float offset = 0.0f, sigma = 0.0f;
    long fs = 48000;
    unsigned long seed = 1;
    int have_n = 0;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-o") == 0 && i + 1 < argc) {
            out = argv[++i];
        } else if (strcmp(argv[i], "-n") == 0 && i + 1 < argc) {
            n = strtol(argv[++i], NULL, 10);
            have_n = 1;
        } else if (strcmp(argv[i], "-f") == 0 && i + 1 < argc) {
            offset = strtof(argv[++i], NULL);
        } else if (strcmp(argv[i], "-s") == 0 && i + 1 < argc) {
            sigma = strtof(argv[++i], NULL);
        } else if (strcmp(argv[i], "-r") == 0 && i + 1 < argc) {
            fs = strtol(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "-seed") == 0 && i + 1 < argc) {
            seed = strtoul(argv[++i], NULL, 10);
        } else {
            return usage(argv[0]);
        }
    }
    if (out == NULL || !have_n || n < 1 || sigma < 0.0f || fs < 8000 || fs > 192000) {
        return usage(argv[0]);
    }

    /* worst-case piece: (30 + MAX_FRAME + FCS + 2) flags/bytes with stuffing, + 0.5 s gap */
    size_t piece_cap = (size_t)fs * 8u;
    size_t cap = (size_t)fs / 5u + (size_t)n * piece_cap;
    int16_t *sig = malloc(cap * sizeof *sig);
    if (sig == NULL) {
        fprintf(stderr, "out of memory\n");
        return 1;
    }
    rng_seed((uint32_t)seed);
    size_t pos = (size_t)fs / 5u;
    memset(sig, 0, pos * sizeof *sig);
    uint8_t frame[MAX_FRAME];
    for (long i = 0; i < n; i++) {
        size_t len = 14u + 2u + MIN_INFO + rng_u32() % (100u - MIN_INFO + 1u);
        sim_random_frame(frame, len);
        const uint8_t *fp = frame;
        sim_cfg_t c = SIM_CFG_300((float)fs);
        c.freq_offset_hz = offset;
        c.noise_sigma = sigma;
        c.tail_samples = (size_t)fs / 2u;
        c.seed = (uint32_t)seed + 1u + (uint32_t)i;
        pos += sim_build(&c, &fp, &len, 1, sig + pos, piece_cap);
    }
    /* the leading silence got no noise from the per-piece builds; add it with its own seed */
    if (sigma > 0.0f) {
        rng_seed((uint32_t)seed);
        for (size_t i = 0; i < (size_t)fs / 5u; i++) {
            float v = sigma * rng_gauss();
            sig[i] = (int16_t)(v > 32767.0f ? 32767.0f : (v < -32768.0f ? -32768.0f : v));
        }
    }
    int rc = wav_write(out, (uint32_t)fs, 1, sig, pos) == 0 ? 0 : 1;
    if (rc != 0) {
        fprintf(stderr, "%s: cannot write\n", out);
    } else {
        printf("%ld\n", n);
    }
    free(sig);
    return rc;
}
