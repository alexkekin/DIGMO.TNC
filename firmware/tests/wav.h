/* Minimal 16-bit PCM WAV reader/writer (PC tools and tests only; uses malloc). */
#ifndef WAV_H
#define WAV_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint32_t fs;
    uint16_t channels;
    size_t frames;     /* samples per channel */
    int16_t *samples;  /* interleaved, frames * channels values */
} wav_t;

/* Read a 16-bit PCM WAV. Unknown chunks (LIST, fact, ...) are skipped, odd chunk sizes
 * are padded. Returns 0, or -1 on I/O error, malformed file, or non-PCM / non-16-bit. */
int wav_read(const char *path, wav_t *w);
void wav_free(wav_t *w);

/* Write a canonical 44-byte-header PCM WAV. Returns 0 or -1. */
int wav_write(const char *path, uint32_t fs, uint16_t channels, const int16_t *samples,
              size_t frames);

#endif /* WAV_H */
