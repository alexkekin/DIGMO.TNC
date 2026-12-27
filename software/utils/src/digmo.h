/* digmo: console utility for the DIGMO.TNC modem. Common definitions. */
#ifndef DIGMO_H
#define DIGMO_H

#define DIGMO_VERSION "1.0.0"

enum {
    DIGMO_EXIT_OK = 0,
    DIGMO_EXIT_USAGE = 1,
    DIGMO_EXIT_PORT = 2,
    DIGMO_EXIT_TIMEOUT = 3,
    DIGMO_EXIT_NOT_DIGMO = 4,
    DIGMO_EXIT_FILE = 5,
    DIGMO_EXIT_FIRMWARE = 6,
    DIGMO_EXIT_TEST = 7, /* loopback test failed or was rejected */
    DIGMO_EXIT_FLASH = 8 /* firmware update failed (bootloader missing, refused or verify) */
};

#define DIGMO_TIMEOUT_MS 1000
#define DIGMO_SAVE_TIMEOUT_MS 10000
#define DIGMO_ADJUST_TIMEOUT_MS 20000
#define DIGMO_TWIST_TIMEOUT_MS 8000

#endif
