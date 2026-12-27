/* Firmware update through the USB CDC bootloader (firmware/app/boot). */
#ifndef DIGMO_CMD_FLASH_H
#define DIGMO_CMD_FLASH_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "cmd.h"
#include "transport.h"

#define FLASH_HELLO_TIMEOUT_MS 300   /* one HELLO probe */
#define FLASH_POLL_MS          250   /* between (re)open attempts */
#define FLASH_APPEAR_MS        10000 /* bootloader / modem must show up within this */
#define FLASH_C7_WAIT_MS       1000  /* reply C7 01; its absence is not an error */

typedef struct {
    /* (Re)opens the same port; NULL while it is gone (message in err). */
    transport_t *(*open)(void *ctx, char *err, size_t errlen);
    void (*sleep_ms)(void *ctx, int ms);
    void *ctx;
    bool tty; /* out is a terminal: the progress line is redrawn with a carriage return */
} flash_port_t;

/* Reads FILE into *img (malloc, caller frees) and checks it as an application image for
   APP_BASE. On failure prints why on err and returns DIGMO_EXIT_FILE; *img is then NULL. */
int cmd_flash_file(const char *path, uint8_t **img, uint32_t *len, FILE *err);

/* Puts the modem into the bootloader (unless it already is there), writes, verifies and starts
   the image, waits for the modem and prints `info`. Returns a DIGMO_EXIT_* code. */
int cmd_flash(flash_port_t *p, const uint8_t *img, uint32_t len, const cmd_ctx_t *c, FILE *out, FILE *ef);

#endif
