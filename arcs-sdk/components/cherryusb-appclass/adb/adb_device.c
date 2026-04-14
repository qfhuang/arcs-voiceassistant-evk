/*
 * Copyright (c) 2024, LISTENAI
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * ADB device HAL - CherryUSB raw vendor-endpoint transport.
 */

#define LOG_TAG "adb.dev"
#include "adb_utils.h"
#include "adb_device.h"

#include "usbd_core.h"

#include "FreeRTOS.h"
#include "task.h"
#include "semphr.h"

#include <string.h>
#include <stdlib.h>

static void (*s_recv_cb)(uint8_t *, uint32_t) = NULL;
static SemaphoreHandle_t s_tx_sem = NULL;
static TaskHandle_t s_rx_dispatch_task = NULL;
static uint32_t s_rx_nbytes = 0;

static uint8_t s_busid;
static struct usbd_endpoint s_ep_out;
static struct usbd_endpoint s_ep_in;

USB_NOCACHE_RAM_SECTION USB_MEM_ALIGNX static uint8_t
    s_rx_buf[USB_ALIGN_UP(ADB_EP_BUFSIZE, CONFIG_USB_ALIGN_SIZE)];
USB_NOCACHE_RAM_SECTION USB_MEM_ALIGNX static uint8_t
    s_tx_buf[USB_ALIGN_UP(ADB_EP_BUFSIZE, CONFIG_USB_ALIGN_SIZE)];

static void adb_dev_rearm_out_ep(void)
{
    if (s_ep_out.ep_addr != 0) {
        s_rx_nbytes = 0;
        memset(s_rx_buf, 0, sizeof(s_rx_buf));
        usbd_ep_start_read(s_busid, s_ep_out.ep_addr, s_rx_buf, sizeof(s_rx_buf));
    }
}

static void adb_ep_out_cb(uint8_t busid, uint8_t ep, uint32_t nbytes)
{
    (void)busid;
    (void)ep;

    s_rx_nbytes = nbytes;
    if (s_rx_dispatch_task) {
        BaseType_t woken = pdFALSE;
        vTaskNotifyGiveFromISR(s_rx_dispatch_task, &woken);
        portYIELD_FROM_ISR(woken);
    }
}

static void adb_rx_dispatch(void *arg)
{
    (void)arg;

    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        
        if (s_recv_cb && s_rx_nbytes > 0) {
            s_recv_cb(s_rx_buf, s_rx_nbytes);
        }
        s_rx_nbytes = 0;
        adb_dev_rearm_out_ep();
    }
}

static void adb_ep_in_cb(uint8_t busid, uint8_t ep, uint32_t nbytes)
{
    if (nbytes == 0) {
        ADB_LOGD("ZLP completed\n");
    }

    if (s_tx_sem) {
        BaseType_t woken = pdFALSE;
        xSemaphoreGiveFromISR(s_tx_sem, &woken);
        portYIELD_FROM_ISR(woken);
    }

    (void)busid;
    (void)ep;
}

static void adb_notify_handler(uint8_t busid, uint8_t event, void *arg)
{
    (void)arg;

    if (event == USBD_EVENT_CONFIGURED) {
        usbd_ep_start_read(busid, s_ep_out.ep_addr, s_rx_buf, sizeof(s_rx_buf));
    } else if (event == USBD_EVENT_RESET) {
        adb_dev_reset(0);
    }
}

struct usbd_interface *adb_dev_init_intf(uint8_t busid,
                                         struct usbd_interface *intf,
                                         uint8_t in_ep, uint8_t out_ep)
{
    s_busid = busid;

    intf->class_interface_handler = NULL;
    intf->class_endpoint_handler = NULL;
    intf->vendor_handler = NULL;
    intf->notify_handler = adb_notify_handler;

    s_ep_out.ep_addr = out_ep;
    s_ep_out.ep_cb = adb_ep_out_cb;
    s_ep_in.ep_addr = in_ep;
    s_ep_in.ep_cb = adb_ep_in_cb;

    usbd_add_endpoint(busid, &s_ep_out);
    usbd_add_endpoint(busid, &s_ep_in);

    if (s_tx_sem == NULL) {
        s_tx_sem = xSemaphoreCreateBinary();
        if (s_tx_sem) {
            xSemaphoreGive(s_tx_sem);
        } else {
            ADB_LOGE("Failed to create ADB TX semaphore\n");
        }
    }

    if (s_rx_dispatch_task == NULL) {
        if (xTaskCreate(adb_rx_dispatch, "adb_rx_d", 512, NULL,
                        CONFIG_ADB_TASK_PRIORITY, &s_rx_dispatch_task) != pdPASS) {
            ADB_LOGE("Failed to create ADB RX dispatch task\n");
        }
    }

    return intf;
}

void adb_dev_init(void)
{
    if (s_tx_sem != NULL) {
        return;
    }

    s_tx_sem = xSemaphoreCreateBinary();
    if (s_tx_sem == NULL) {
        ADB_LOGE("Failed to create ADB TX semaphore\n");
        return;
    }
    xSemaphoreGive(s_tx_sem);
}

bool adb_dev_deinit(void)
{
    s_recv_cb = NULL;
    if (s_rx_dispatch_task) {
        vTaskDelete(s_rx_dispatch_task);
        s_rx_dispatch_task = NULL;
    }
    if (s_tx_sem) {
        vSemaphoreDelete(s_tx_sem);
        s_tx_sem = NULL;
    }
    return true;
}

void adb_dev_reset(uint8_t rhport)
{
    (void)rhport;
    if (s_tx_sem) {
        xSemaphoreGive(s_tx_sem);
    }

    s_rx_nbytes = 0;
    if (s_rx_dispatch_task) {
        xTaskNotifyStateClear(s_rx_dispatch_task);
    }

    adb_dev_rearm_out_ep();
}

void adb_dev_recv_cb_set(void (*cb)(uint8_t *, uint32_t))
{
    s_recv_cb = cb;
}

bool adb_dev_send(uint8_t *buf, uint32_t len)
{
    if (xSemaphoreTake(s_tx_sem, pdMS_TO_TICKS(500)) != pdTRUE) {
        ADB_LOGW("ADB TX timeout\n");
        return false;
    }

    if (len > 0 && buf != NULL) {
        if (len > sizeof(s_tx_buf)) {
            xSemaphoreGive(s_tx_sem);
            ADB_LOGE("ADB TX len %lu exceeds buffer %u\n",
                     (unsigned long)len, (unsigned)sizeof(s_tx_buf));
            return false;
        }
        memcpy(s_tx_buf, buf, len);
    }

    int ret = usbd_ep_start_write(s_busid, s_ep_in.ep_addr, s_tx_buf, len);
    if (ret < 0) {
        xSemaphoreGive(s_tx_sem);
        ADB_LOGE("usbd_ep_start_write failed: %d\n", ret);
        return false;
    }

    return true;
}
