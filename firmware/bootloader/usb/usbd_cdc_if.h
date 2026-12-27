/* CDC interface of the bootloader: received bytes go to a 2 KB ring that the main loop drains. */
#ifndef BOOT_USBD_CDC_IF_H
#define BOOT_USBD_CDC_IF_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "usbd_cdc.h"

#define CDC_RX_RING_SIZE 2048u /* power of two */

extern USBD_CDC_ItfTypeDef USBD_Interface_fops_FS;
extern USBD_HandleTypeDef hUsbDeviceFS;

/* USBD_Init + CDC class + start; Error_Handler on failure. */
void cdc_start(void);
/* Detach from the bus and release the USB peripheral (clock and interrupt off). */
void cdc_stop(void);
bool cdc_configured(void);
/* Copies up to max received bytes; re-arms the OUT endpoint once there is room again. */
size_t cdc_read(uint8_t *buf, size_t max);
/* After a USB reset / re-enumeration: drops the bytes of the previous session and returns true
 * once, so the caller can restart its frame decoder. Call before reading. */
bool cdc_resync(void);
/* An IN transfer is in flight (the buffer passed to CDC_Transmit_FS must stay untouched). */
bool cdc_tx_busy(void);
uint8_t CDC_Transmit_FS(uint8_t *Buf, uint16_t Len);

#endif
