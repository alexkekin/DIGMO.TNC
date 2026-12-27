/* CDC interface of the bootloader (replaces the application's USB_Device/App/usbd_cdc_if.c and
 * app/board/usb_cdc.c, without FreeRTOS). The USB interrupt stores each OUT packet in a ring;
 * the endpoint is re-armed only while the ring can take another full packet, otherwise the host
 * is NAKed until the main loop has drained it (same flow control as the application). */
#include "usbd_cdc_if.h"

#include <string.h>

#include "boot_main.h"
#include "usbd_core.h"
#include "usbd_desc.h"

USBD_HandleTypeDef hUsbDeviceFS;

static uint8_t rx_packet[CDC_DATA_FS_OUT_PACKET_SIZE];
static uint8_t ring[CDC_RX_RING_SIZE];
static volatile uint32_t ring_head; /* written by the USB interrupt only */
static volatile uint32_t ring_tail; /* written by the main loop only */
static volatile bool rx_paused;     /* set in the interrupt, cleared with the interrupt disabled */
/* USB reset / re-enumeration: the interrupt cannot move ring_tail (the main loop owns it), so it
 * records where the old session ended (discard_to) and bumps reinit_count; the main loop drops
 * everything up to there in cdc_resync() and restarts its frame decoder. Until then the free
 * space is counted from discard_to, so a new session never finds the ring full of old bytes. */
static volatile uint32_t discard_to;
static volatile uint32_t reinit_count; /* written by the interrupt only */
static volatile uint32_t reinit_seen;  /* written by the main loop only, interrupt disabled */

/* Line coding set by the host, echoed back on GET_LINE_CODING (115200 8N1 by default). */
static uint8_t line_coding[7] = {0x00, 0xC2, 0x01, 0x00, 0, 0, 8};

static uint32_t ring_free(void)
{
    uint32_t tail = reinit_count != reinit_seen ? discard_to : ring_tail;
    return CDC_RX_RING_SIZE - (ring_head - tail);
}

static void rx_arm(void)
{
    USBD_CDC_SetRxBuffer(&hUsbDeviceFS, rx_packet);
    (void)USBD_CDC_ReceivePacket(&hUsbDeviceFS);
}

static int8_t CDC_Init_FS(void)
{
    USBD_CDC_SetTxBuffer(&hUsbDeviceFS, NULL, 0);
    USBD_CDC_SetRxBuffer(&hUsbDeviceFS, rx_packet);
    rx_paused = false; /* the class init arms the OUT endpoint itself */
    discard_to = ring_head; /* bytes of the previous session are dropped by cdc_resync() */
    reinit_count++;
    return USBD_OK;
}

static int8_t CDC_DeInit_FS(void)
{
    return USBD_OK;
}

static int8_t CDC_Control_FS(uint8_t cmd, uint8_t *pbuf, uint16_t length)
{
    if (cmd == CDC_SET_LINE_CODING && length >= sizeof line_coding) {
        memcpy(line_coding, pbuf, sizeof line_coding);
    } else if (cmd == CDC_GET_LINE_CODING) {
        memcpy(pbuf, line_coding, sizeof line_coding);
    }
    return USBD_OK;
}

static int8_t CDC_Receive_FS(uint8_t *buf, uint32_t *len)
{
    uint32_t n = *len;
    uint32_t head = ring_head;
    if (n > ring_free()) {
        n = ring_free(); /* cannot happen: armed only with a full packet free */
    }
    for (uint32_t i = 0; i < n; i++) {
        ring[(head + i) & (CDC_RX_RING_SIZE - 1u)] = buf[i];
    }
    __DMB(); /* bytes before the index (compiler and memory barrier) */
    ring_head = head + n;
    if (ring_free() >= CDC_DATA_FS_OUT_PACKET_SIZE) {
        rx_arm();
    } else {
        rx_paused = true;
    }
    return USBD_OK;
}

static int8_t CDC_TransmitCplt_FS(uint8_t *buf, uint32_t *len, uint8_t epnum)
{
    (void)buf;
    (void)len;
    (void)epnum;
    return USBD_OK;
}

USBD_CDC_ItfTypeDef USBD_Interface_fops_FS = {
    CDC_Init_FS, CDC_DeInit_FS, CDC_Control_FS, CDC_Receive_FS, CDC_TransmitCplt_FS,
};

void cdc_start(void)
{
    if (USBD_Init(&hUsbDeviceFS, &CDC_Desc, DEVICE_FS) != USBD_OK ||
        USBD_RegisterClass(&hUsbDeviceFS, &USBD_CDC) != USBD_OK ||
        USBD_CDC_RegisterInterface(&hUsbDeviceFS, &USBD_Interface_fops_FS) != USBD_OK ||
        USBD_Start(&hUsbDeviceFS) != USBD_OK) {
        Error_Handler();
    }
}

void cdc_stop(void)
{
    (void)USBD_Stop(&hUsbDeviceFS);   /* pull-up off: the host sees a detach */
    (void)USBD_DeInit(&hUsbDeviceFS); /* class off, HAL_PCD_DeInit: USB clock and IRQ off */
}

bool cdc_configured(void)
{
    return hUsbDeviceFS.dev_state == USBD_STATE_CONFIGURED;
}

size_t cdc_read(uint8_t *buf, size_t max)
{
    uint32_t tail = ring_tail;
    uint32_t avail = ring_head - tail;
    size_t n = avail < max ? avail : max;
    for (size_t i = 0; i < n; i++) {
        buf[i] = ring[(tail + i) & (CDC_RX_RING_SIZE - 1u)];
    }
    __DMB(); /* bytes copied out before the slot is released */
    ring_tail = tail + (uint32_t)n;
    if (rx_paused) {
        HAL_NVIC_DisableIRQ(USB_LP_IRQn);
        if (rx_paused && ring_free() >= CDC_DATA_FS_OUT_PACKET_SIZE) {
            rx_paused = false;
            rx_arm();
        }
        HAL_NVIC_EnableIRQ(USB_LP_IRQn);
    }
    return n;
}

bool cdc_resync(void)
{
    bool reinit = false;
    if (reinit_count == reinit_seen) {
        return false; /* common case, no interrupt masking per byte */
    }
    HAL_NVIC_DisableIRQ(USB_LP_IRQn);
    if (reinit_count != reinit_seen) {
        reinit_seen = reinit_count;
        ring_tail = discard_to;
        reinit = true;
    }
    HAL_NVIC_EnableIRQ(USB_LP_IRQn);
    return reinit;
}

bool cdc_tx_busy(void)
{
    const USBD_CDC_HandleTypeDef *hcdc = (const USBD_CDC_HandleTypeDef *)hUsbDeviceFS.pClassData;
    return hcdc != NULL && hcdc->TxState != 0u;
}

uint8_t CDC_Transmit_FS(uint8_t *Buf, uint16_t Len)
{
    USBD_CDC_HandleTypeDef *hcdc = (USBD_CDC_HandleTypeDef *)hUsbDeviceFS.pClassData;
    if (hcdc == NULL) {
        return USBD_FAIL; /* not configured, or the cable was just pulled */
    }
    if (hcdc->TxState != 0u) {
        return USBD_BUSY;
    }
    USBD_CDC_SetTxBuffer(&hUsbDeviceFS, Buf, Len);
    return USBD_CDC_TransmitPacket(&hUsbDeviceFS);
}
