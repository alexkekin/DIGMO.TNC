/* Host tool run after the ARM build.
 *   app_desc <in.bin> <desc_out.bin>  fills the image descriptor of in.bin in place and writes
 *                                     its 16 bytes to desc_out.bin
 *   app_desc --check <in.bin>         exit 0 if the image passes app_image_check, else prints why
 * Both outputs are written to "<name>.tmp" first and renamed only when complete, so a failure
 * never leaves a truncated image behind. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app_image.h"

static uint8_t *read_file(const char *path, long *size)
{
    FILE *f = fopen(path, "rb");
    if (!f) {
        return NULL;
    }
    uint8_t *buf = NULL;
    if (fseek(f, 0, SEEK_END) == 0 && (*size = ftell(f)) >= 0 && fseek(f, 0, SEEK_SET) == 0) {
        buf = malloc((size_t)*size + 1);
        if (buf && fread(buf, 1, (size_t)*size, f) != (size_t)*size) {
            free(buf);
            buf = NULL;
        }
    }
    fclose(f);
    return buf;
}

/* Writes data to path via path.tmp; 0 on success. */
static int write_file(const char *path, const uint8_t *data, size_t n)
{
    char tmp[4096];
    if (snprintf(tmp, sizeof tmp, "%s.tmp", path) >= (int)sizeof tmp) {
        return -1;
    }
    FILE *f = fopen(tmp, "wb");
    if (!f) {
        return -1;
    }
    int bad = fwrite(data, 1, n, f) != n;
    bad |= fclose(f) != 0;
    if (bad) {
        remove(tmp);
        return -1;
    }
    remove(path); /* rename() does not replace an existing file on every platform */
    if (rename(tmp, path) != 0) {
        remove(tmp);
        return -1;
    }
    return 0;
}

int main(int argc, char **argv)
{
    long size;
    if (argc == 3 && strcmp(argv[1], "--check") == 0) {
        uint8_t *img = read_file(argv[2], &size);
        if (!img) {
            fprintf(stderr, "app_desc: cannot read %s\n", argv[2]);
            return 2;
        }
        static const char *const names[] = {"ok", "no descriptor", "bad length", "bad crc",
                                            "bad vectors"};
        app_check_t r = app_image_check(img, (uint32_t)size, APP_BASE);
        free(img);
        if (r != APP_OK) {
            fprintf(stderr, "app_desc: %s: %s\n", argv[2], names[r]);
            return 1;
        }
        return 0;
    }
    if (argc != 3) {
        fprintf(stderr, "usage: app_desc <in.bin> <desc_out.bin> | --check <in.bin>\n");
        return 2;
    }
    uint8_t *img = read_file(argv[1], &size);
    if (!img) {
        fprintf(stderr, "app_desc: cannot read %s\n", argv[1]);
        return 2;
    }
    if (size < (long)(APP_DESC_OFFSET + sizeof(app_desc_t)) || size > (long)APP_REGION_SIZE) {
        fprintf(stderr, "app_desc: bad image size %ld\n", size);
        free(img);
        return 2;
    }
    app_desc_fill(img, (uint32_t)size);
    /* Descriptor first: if the image write then fails, the stale .bin stays as it was. */
    int rc = write_file(argv[2], img + APP_DESC_OFFSET, sizeof(app_desc_t));
    if (rc == 0) {
        rc = write_file(argv[1], img, (size_t)size);
    }
    free(img);
    if (rc != 0) {
        fprintf(stderr, "app_desc: write failed\n");
        return 2;
    }
    return 0;
}
