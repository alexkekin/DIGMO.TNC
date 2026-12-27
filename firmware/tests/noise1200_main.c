/* noise1200 [noise|lock|false]: white-noise reception, DCD lock and false DCD of the 1200 path
 * through modem_rx at 48 kHz, mark amplitude 16000 (PC benchmark tool, not a ctest; ~30 s).
 * Output lines:
 *   noise <sigma> <good>/200     200 UI frames of 20..120 bytes, 30 flags, 0.1 s gaps
 *   lock <sigma> mean <m> max <M> unlocked <u>/40   flags until DCD, 40-flag preamble
 *   false_dcd <sigma> <events>   1200 DCD off->on transitions in 500 s of noise only
 * The optional argument runs one section only.
 * Reference before the input band-pass (main 2026-12-03, same harness): noise sigma
 * 6000..16000 = 200/200/200/145/33/3, lock sigma 3000/7000/10000 mean 6.7/7.2/10.3
 * (max 8/13/24), false_dcd 0 at sigma 1000/3000/7000/12000. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "modem_rx.h"
#include "sim.h"
#include "test_util.h"

#define FS 48000.0f
#define NFRAMES 200u
#define MAX_LEN 120u
#define LOCK_SEEDS 40u
#define LOCK_FLAGS 40u
#define FALSE_SECONDS 500u

static size_t g_good;

static void on_frame(void *ctx, modem_speed_t speed, const uint8_t *f, size_t len, bool ok)
{
    (void)ctx;
    (void)f;
    (void)len;
    if (ok && speed == MODEM_SPEED_1200) {
        g_good++;
    }
}

static int16_t clip(float v)
{
    return (int16_t)(v > 32767.0f ? 32767.0f : (v < -32768.0f ? -32768.0f : v));
}

static void run_noise(void)
{
    static uint8_t frames[NFRAMES][MAX_LEN];
    static const uint8_t *fp[NFRAMES];
    static size_t lens[NFRAMES];
    rng_seed(1);
    for (size_t i = 0; i < NFRAMES; i++) {
        lens[i] = 20u + rng_u32() % (MAX_LEN - 20u + 1u);
        sim_random_frame(frames[i], lens[i]);
        fp[i] = frames[i];
    }
    size_t cap = (size_t)NFRAMES * 70000u;
    int16_t *sig = malloc(cap * sizeof *sig);
    if (sig == NULL) {
        exit(1);
    }
    static const float sigmas[] = { 6000.0f, 8000.0f, 10000.0f, 12000.0f, 14000.0f, 16000.0f };
    for (size_t s = 0; s < sizeof sigmas / sizeof sigmas[0]; s++) {
        sim_cfg_t c = SIM_CFG_DEFAULT(FS);
        c.noise_sigma = sigmas[s];
        c.lead_samples = c.gap_samples = c.tail_samples = (size_t)(FS / 10.0f);
        c.seed = 1u;
        size_t n = sim_build(&c, fp, lens, NFRAMES, sig, cap);
        if (n >= cap) {
            fprintf(stderr, "noise: buffer too small\n");
            exit(1);
        }
        static modem_rx_t rx;
        modem_rx_cb_t cb = { on_frame, NULL, NULL };
        modem_rx_init(&rx, FS, MODEM_SPEED_1200, &cb);
        g_good = 0;
        for (size_t i = 0; i < n; i += 48u) {
            modem_rx_process(&rx, sig + i, n - i < 48u ? n - i : 48u);
        }
        printf("noise %.0f %zu/%u\n", (double)sigmas[s], g_good, NFRAMES);
        fflush(stdout);
    }
    free(sig);
}

static void run_lock(void)
{
    static const float sigmas[] = { 3000.0f, 7000.0f, 10000.0f };
    static uint8_t frame[30];
    sim_random_frame(frame, sizeof frame);
    const uint8_t *fp = frame;
    size_t len = sizeof frame;
    size_t lead = (size_t)(FS / 2.0f);
    size_t flag_len = (size_t)(8.0f * FS / 1200.0f + 0.5f);
    static int16_t sig[200000];
    for (size_t s = 0; s < sizeof sigmas / sizeof sigmas[0]; s++) {
        double sum = 0.0;
        size_t max = 0, locked = 0, unlocked = 0;
        for (uint32_t seed = 1; seed <= LOCK_SEEDS; seed++) {
            sim_cfg_t c = SIM_CFG_DEFAULT(FS);
            c.noise_sigma = sigmas[s];
            c.flags_before = LOCK_FLAGS;
            c.lead_samples = lead;
            c.tail_samples = (size_t)(FS / 10.0f);
            c.seed = seed;
            size_t n = sim_build(&c, &fp, &len, 1, sig, sizeof sig / sizeof sig[0]);
            static modem_rx_t rx;
            modem_rx_cb_t cb = { on_frame, NULL, NULL };
            modem_rx_init(&rx, FS, MODEM_SPEED_1200, &cb);
            size_t at = 0;
            bool found = false;
            for (size_t i = 0; i < n && !found; i++) {
                modem_rx_process(&rx, sig + i, 1u);
                if (i >= lead && modem_rx_speed_dcd(&rx, MODEM_SPEED_1200)) {
                    at = i - lead;
                    found = true;
                }
            }
            size_t flags = at / flag_len + 1u;
            if (!found || flags > LOCK_FLAGS) {
                unlocked++;
                continue;
            }
            locked++;
            sum += (double)flags;
            max = flags > max ? flags : max;
        }
        printf("lock %.0f mean %.1f max %zu unlocked %zu/%u\n", (double)sigmas[s],
               locked ? sum / (double)locked : 0.0, max, unlocked, LOCK_SEEDS);
        fflush(stdout);
    }
}

static void run_false(void)
{
    static const float sigmas[] = { 1000.0f, 3000.0f, 7000.0f, 12000.0f };
    static int16_t chunk[48000];
    for (size_t s = 0; s < sizeof sigmas / sizeof sigmas[0]; s++) {
        static modem_rx_t rx;
        modem_rx_cb_t cb = { on_frame, NULL, NULL };
        modem_rx_init(&rx, FS, MODEM_SPEED_1200, &cb);
        rng_seed(77u);
        size_t events = 0;
        bool prev = false;
        for (unsigned sec = 0; sec < FALSE_SECONDS; sec++) {
            for (size_t i = 0; i < 48000u; i++) {
                chunk[i] = clip(sigmas[s] * rng_gauss());
            }
            for (size_t i = 0; i < 48000u; i++) {
                modem_rx_process(&rx, chunk + i, 1u);
                bool d = modem_rx_speed_dcd(&rx, MODEM_SPEED_1200);
                events += d && !prev;
                prev = d;
            }
        }
        printf("false_dcd %.0f %zu\n", (double)sigmas[s], events);
        fflush(stdout);
    }
}

int main(int argc, char **argv)
{
    const char *only = argc > 1 ? argv[1] : "";
    if (*only == '\0' || strcmp(only, "noise") == 0) {
        run_noise();
    }
    if (*only == '\0' || strcmp(only, "lock") == 0) {
        run_lock();
    }
    if (*only == '\0' || strcmp(only, "false") == 0) {
        run_false();
    }
    return 0;
}
