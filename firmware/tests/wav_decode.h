/* Decode a WAV recording with the modem receive chain (PC benchmark tool). */
#ifndef WAV_DECODE_H
#define WAV_DECODE_H

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "modem_rx.h"
#include "wav.h"

/* Highest supported sample rate: 48 samples per 1200-baud bit (the tested range). */
#define WAV_DECODE_MAX_FS 57600u

/* True if the demodulator handles sample rate fs: fs in [4800, WAV_DECODE_MAX_FS]. */
bool wav_decode_fs_supported(uint32_t fs);

/* Run modem_rx at `speed` over one channel of w. Returns the number of good-FCS frames; if
 * verbose_out is not NULL, prints one TNC2 line per good frame to it. *bad_out (may be
 * NULL) receives the number of bad-FCS frames reported by the receiver; good_by_speed
 * (may be NULL) receives the good-frame counts indexed by modem_speed_t (1200, 300, 9600, m17).
 * Verbose lines are prefixed "[1200] ", "[300] ", "[9600] ", or "[m17] ". Returns 0 if
 * the channel does not exist or the sample rate is unsupported. */
size_t wav_decode_run(const wav_t *w, unsigned channel, modem_speed_t speed, FILE *verbose_out,
                      size_t *bad_out, size_t good_by_speed[MODEM_SPEED_COUNT]);

#endif /* WAV_DECODE_H */
