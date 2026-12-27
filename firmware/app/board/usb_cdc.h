/*
 * USB CDC glue between the ST CDC class callbacks (usbd_cdc_if.c USER CODE, USB interrupt) and
 * the io task. The *_isr functions are called only from those callbacks; everything else from
 * the io task. Received bytes go through a static StreamBuffer; TX complete and CDC (re)init are
 * counters the io task compares with the values it saw last. Every callback notifies the io task.
 */
#ifndef USB_CDC_H
#define USB_CDC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "FreeRTOS.h"
#include "task.h"

#define USB_CDC_RX_BUF 512u

/* Before the scheduler starts. */
void usb_cdc_init(TaskHandle_t io_task);

/* Up to max received bytes, non-blocking. */
size_t usb_cdc_read(uint8_t *buf, size_t max);

/* The device is enumerated and configured by the host. */
bool usb_cdc_configured(void);

/* The IN endpoint is carrying a transfer (CDC TxState != 0). */
bool usb_cdc_tx_busy(void);

/* Start an IN transfer of buf (must stay valid until TX complete); true if it was started. */
bool usb_cdc_write(uint8_t *buf, uint16_t len);

uint32_t usb_cdc_tx_complete_count(void);
uint32_t usb_cdc_init_count(void);
uint32_t usb_cdc_rx_dropped(void); /* host bytes that did not fit into the StreamBuffer */

/* Io task, after draining: re-arm the OUT endpoint if reception was paused for lack of space. */
void usb_cdc_rx_resume(void);

/* Io task, after a CDC re-init: discard buffered host input (it may end mid-frame). */
void usb_cdc_rx_flush(void);

/* Stores the packet and re-arms the OUT endpoint with buf only while the StreamBuffer has room
 * for another full packet (64 B); otherwise reception pauses (the host is NAKed) until
 * usb_cdc_rx_resume. */
void usb_cdc_rx_isr(uint8_t *buf, uint32_t len);
void usb_cdc_tx_complete_isr(void);
void usb_cdc_reinit_isr(void);

#endif /* USB_CDC_H */
