/* Minimal 16-bit PCM WAV reader/writer (PC tools and tests only). */
#include "wav.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static uint16_t rd16(const uint8_t *p)
{
    return (uint16_t)(p[0] | p[1] << 8);
}

static void wr32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static void wr16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

/* Whole file into a malloc'ed buffer; NULL on error. */
static uint8_t *slurp(const char *path, size_t *len)
{
    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        return NULL;
    }
    uint8_t *buf = NULL;
    size_t n = 0, cap = 0;
    for (;;) {
        if (n == cap) {
            cap = cap ? cap * 2u : 65536u;
            uint8_t *nb = realloc(buf, cap);
            if (nb == NULL) {
                free(buf);
                fclose(f);
                return NULL;
            }
            buf = nb;
        }
        size_t r = fread(buf + n, 1, cap - n, f);
        n += r;
        if (r == 0) {
            break;
        }
    }
    int err = ferror(f);
    fclose(f);
    if (err) {
        free(buf);
        return NULL;
    }
    *len = n;
    return buf;
}

int wav_read(const char *path, wav_t *w)
{
    size_t len;
    uint8_t *b = slurp(path, &len);
    if (b == NULL) {
        return -1;
    }
    int rc = -1;
    if (len < 12 || memcmp(b, "RIFF", 4) != 0 || memcmp(b + 8, "WAVE", 4) != 0) {
        goto out;
    }
    int have_fmt = 0;
    uint16_t channels = 0;
    uint32_t fs = 0;
    size_t pos = 12;
    while (pos + 8 <= len) {
        uint32_t csz = rd32(b + pos + 4);
        const uint8_t *c = b + pos + 8;
        size_t avail = len - (pos + 8);
        if (memcmp(b + pos, "fmt ", 4) == 0) {
            if (csz < 16 || csz > avail) {
                goto out;
            }
            uint16_t tag = rd16(c);
            if (tag == 0xFFFEu && csz >= 40 && rd16(c + 24) == 1u) {
                tag = 1; /* WAVE_FORMAT_EXTENSIBLE carrying PCM */
            }
            channels = rd16(c + 2);
            fs = rd32(c + 4);
            if (tag != 1u || rd16(c + 14) != 16u || channels == 0 || fs == 0) {
                goto out;
            }
            have_fmt = 1;
        } else if (memcmp(b + pos, "data", 4) == 0) {
            if (!have_fmt) {
                goto out;
            }
            size_t dsz = csz < avail ? csz : avail; /* tolerate truncated / streamed files */
            size_t frames = dsz / ((size_t)channels * 2u);
            int16_t *s = malloc(frames * channels * sizeof(int16_t) + 1u);
            if (s == NULL) {
                goto out;
            }
            for (size_t i = 0; i < frames * channels; i++) {
                s[i] = (int16_t)rd16(c + 2u * i);
            }
            w->fs = fs;
            w->channels = channels;
            w->frames = frames;
            w->samples = s;
            rc = 0;
            goto out;
        }
        if ((size_t)csz > avail) {
            goto out;
        }
        pos += 8u + (size_t)csz + (csz & 1u);
    }
out:
    free(b);
    return rc;
}

void wav_free(wav_t *w)
{
    free(w->samples);
    w->samples = NULL;
    w->frames = 0;
}

int wav_write(const char *path, uint32_t fs, uint16_t channels, const int16_t *samples,
              size_t frames)
{
    size_t nsamp = frames * channels;
    size_t dbytes = nsamp * 2u;
    if (channels == 0 || dbytes > 0xFFFFFFFFu - 36u) {
        return -1;
    }
    uint8_t h[44];
    memcpy(h, "RIFF", 4);
    wr32(h + 4, (uint32_t)(36u + dbytes));
    memcpy(h + 8, "WAVEfmt ", 8);
    wr32(h + 16, 16);
    wr16(h + 20, 1);
    wr16(h + 22, channels);
    wr32(h + 24, fs);
    wr32(h + 28, fs * channels * 2u);
    wr16(h + 32, (uint16_t)(channels * 2u));
    wr16(h + 34, 16);
    memcpy(h + 36, "data", 4);
    wr32(h + 40, (uint32_t)dbytes);

    uint8_t *d = malloc(dbytes + 1u);
    if (d == NULL) {
        return -1;
    }
    for (size_t i = 0; i < nsamp; i++) {
        wr16(d + 2u * i, (uint16_t)samples[i]);
    }
    FILE *f = fopen(path, "wb");
    int rc = -1;
    if (f != NULL) {
        if (fwrite(h, 1, sizeof h, f) == sizeof h && fwrite(d, 1, dbytes, f) == dbytes) {
            rc = 0;
        }
        if (fclose(f) != 0) {
            rc = -1;
        }
    }
    free(d);
    return rc;
}
