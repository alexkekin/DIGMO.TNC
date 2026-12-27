/* Board serial number (HAL): the 96-bit unique device ID as 24 hex digits. */
#ifndef BOARD_SERIAL_H
#define BOARD_SERIAL_H

/* UID words 0, 1, 2, each as 8 upper-case hex digits, NUL-terminated. */
void board_serial(char out[25]);

#endif /* BOARD_SERIAL_H */
