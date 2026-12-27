#include "usb_cdc.h"

#include "main.h"
#include "stream_buffer.h"
#include "usbd_cdc_if.h"

extern USBD_HandleTypeDef hUsbDeviceFS; /* usb_device.c */

static StaticStreamBuffer_t rx_sb_struct;
static uint8_t rx_sb_storage[USB_CDC_RX_BUF + 1u]; /* a stream buffer keeps one byte unused */
static StreamBufferHandle_t rx_sb;
static TaskHandle_t io_task;

/* Written only in the USB interrupt, read by the io task. */
static volatile uint32_t tx_complete_count;
static volatile uint32_t init_count;
static volatile uint32_t rx_dropped;

/* Reception paused for lack of space: set in the USB interrupt, cleared by the io task with the
 * USB interrupt disabled. */
static volatile bool rx_paused;
static uint8_t *rx_buf;

void usb_cdc_init(TaskHandle_t task)
{
    rx_sb = xStreamBufferCreateStatic(sizeof rx_sb_storage, 1, rx_sb_storage, &rx_sb_struct);
    io_task = task;
}

size_t usb_cdc_read(uint8_t *buf, size_t max)
{
    return xStreamBufferReceive(rx_sb, buf, max, 0);
}

bool usb_cdc_configured(void)
{
    return hUsbDeviceFS.dev_state == USBD_STATE_CONFIGURED;
}

bool usb_cdc_tx_busy(void)
{
    HAL_NVIC_DisableIRQ(USB_LP_IRQn);
    const USBD_CDC_HandleTypeDef *hcdc = (const USBD_CDC_HandleTypeDef *)hUsbDeviceFS.pClassData;
    bool busy = hcdc != NULL && hcdc->TxState != 0u;
    HAL_NVIC_EnableIRQ(USB_LP_IRQn);
    return busy;
}

bool usb_cdc_write(uint8_t *buf, uint16_t len)
{
    HAL_NVIC_DisableIRQ(USB_LP_IRQn);
    bool ok = CDC_Transmit_FS(buf, len) == USBD_OK;
    HAL_NVIC_EnableIRQ(USB_LP_IRQn);
    return ok;
}

uint32_t usb_cdc_tx_complete_count(void)
{
    return tx_complete_count;
}

uint32_t usb_cdc_init_count(void)
{
    return init_count;
}

uint32_t usb_cdc_rx_dropped(void)
{
    return rx_dropped;
}

static void wake_io(BaseType_t *woken)
{
    if (io_task != NULL) {
        vTaskNotifyGiveFromISR(io_task, woken);
    }
}

/* True when the StreamBuffer can take another full OUT packet. */
static bool rx_room(void)
{
    return xStreamBufferSpacesAvailable(rx_sb) >= CDC_DATA_FS_OUT_PACKET_SIZE;
}

static void rx_arm(uint8_t *buf)
{
    USBD_CDC_SetRxBuffer(&hUsbDeviceFS, buf);
    (void)USBD_CDC_ReceivePacket(&hUsbDeviceFS);
}

void usb_cdc_rx_isr(uint8_t *buf, uint32_t len)
{
    BaseType_t woken = pdFALSE;
    size_t sent = 0;
    if (rx_sb != NULL) {
        sent = xStreamBufferSendFromISR(rx_sb, buf, len, &woken);
    }
    rx_dropped += len - (uint32_t)sent;
    if (rx_sb == NULL || rx_room()) {
        rx_arm(buf);
    } else {
        rx_buf = buf;
        rx_paused = true; /* the host is NAKed until the io task has drained the buffer */
    }
    wake_io(&woken);
    portYIELD_FROM_ISR(woken);
}

void usb_cdc_rx_resume(void)
{
    HAL_NVIC_DisableIRQ(USB_LP_IRQn);
    if (rx_paused && rx_room()) {
        rx_paused = false;
        rx_arm(rx_buf);
    }
    HAL_NVIC_EnableIRQ(USB_LP_IRQn);
}

void usb_cdc_tx_complete_isr(void)
{
    BaseType_t woken = pdFALSE;
    tx_complete_count++;
    wake_io(&woken);
    portYIELD_FROM_ISR(woken);
}

void usb_cdc_reinit_isr(void)
{
    BaseType_t woken = pdFALSE;
    init_count++;
    rx_paused = false; /* the class init arms the OUT endpoint itself */
    wake_io(&woken);
    portYIELD_FROM_ISR(woken);
}

void usb_cdc_rx_flush(void)
{
    HAL_NVIC_DisableIRQ(USB_LP_IRQn);
    (void)xStreamBufferReset(rx_sb); /* no task waits on it: reads never block */
    HAL_NVIC_EnableIRQ(USB_LP_IRQn);
}
