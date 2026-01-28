/*
 * Copyright (c) 2024 ListenAI
 * SPDX-License-Identifier: MIT
 *
 * cAT UART Adapter Implementation for ARCS SDK
 */

#include "cat_uart_adapter.h"
#include "lisa_device.h"
#include "lisa_uart.h"

#include <string.h>
#include <stdlib.h>

#include "FreeRTOS.h"
#include "task.h"
#include "semphr.h"

#define LOG_TAG "cat_uart"
#include "lisa_log.h"

/* Adapter context structure */
struct cat_uart_adapter {
    lisa_device_t *uart_dev;
    cat_uart_config_t config;

    /* IO interface for cAT */
    struct cat_io_interface io_interface;
    struct cat_mutex_interface mutex_interface;

    /* Task control */
    TaskHandle_t task_handle;
    SemaphoreHandle_t mutex;
    volatile bool task_running;

    struct cat_object *cat_obj;
};

/* Static adapter instance (for simple single-instance use) */
static struct cat_uart_adapter *s_adapter = NULL;

/* cAT mutex interface implementations */
static int cat_mutex_lock(void)
{
    if (!s_adapter || !s_adapter->mutex) {
        return -1;
    }
    
    return (xSemaphoreTakeRecursive(s_adapter->mutex, portMAX_DELAY) == pdTRUE) ? 0 : -1;
}

static int cat_mutex_unlock(void)
{
    if (!s_adapter || !s_adapter->mutex) {
        return -1;
    }
    
    return (xSemaphoreGiveRecursive(s_adapter->mutex) == pdTRUE) ? 0 : -1;
}

/* cAT IO interface write implementation */
static int cat_io_write(char ch)
{
    if (!s_adapter || !s_adapter->uart_dev) {
        return 0;
    }

    lisa_uart_poll_out(s_adapter->uart_dev, (uint8_t)ch);
    return 1;
}

/* cAT IO interface read implementation */
static int cat_io_read(char *ch)
{
    if (!s_adapter || !s_adapter->uart_dev || !ch) {
        return 0;
    }

    uint8_t data;
    /* Use poll_in directly - non-blocking */
    if (lisa_uart_poll_in(s_adapter->uart_dev, &data) == LISA_DEVICE_OK) {
        *ch = (char)data;
        return 1;
    }

    return 0;
}



cat_uart_adapter_t *cat_uart_adapter_init(const cat_uart_config_t *config)
{
    if (!config || !config->uart_device_name) {
        LOGE("Invalid config");
        return NULL;
    }

    /* Allocate adapter context */
    cat_uart_adapter_t *adapter = (cat_uart_adapter_t *)malloc(sizeof(cat_uart_adapter_t));
    if (!adapter) {
        LOGE("Failed to allocate adapter");
        return NULL;
    }
    memset(adapter, 0, sizeof(cat_uart_adapter_t));

    /* Copy configuration */
    memcpy(&adapter->config, config, sizeof(cat_uart_config_t));

    /* Get UART device */
    adapter->uart_dev = lisa_device_get(config->uart_device_name);
    if (!adapter->uart_dev) {
        LOGE("Failed to get UART device: %s", config->uart_device_name);
        free(adapter);
        return NULL;
    }

    /* Configure UART */
    lisa_uart_config_t uart_config = {
        .baudrate = config->baudrate ? config->baudrate : 115200,
        .data_bits = LISA_UART_DATA_BITS_8,
        .stop_bits = LISA_UART_STOP_BITS_1,
        .parity = LISA_UART_PARITY_NONE,
        .flow_ctrl = LISA_UART_FLOW_CONTROL_NONE,
        .transfer_mode = LISA_UART_TRANSFER_MODE_INTERRUPT,
    };

    int ret = lisa_uart_configure(adapter->uart_dev, &uart_config);
    if (ret < 0) {
        LOGE("Failed to configure UART: %d", ret);
        free(adapter);
        return NULL;
    }

    /* Enable RX */
    ret = lisa_uart_rx_enable(adapter->uart_dev);
    if (ret < 0) {
        LOGE("Failed to enable UART RX: %d", ret);
        free(adapter);
        return NULL;
    }

    /* Setup IO interface */
    adapter->io_interface.write = cat_io_write;
    adapter->io_interface.read = cat_io_read;

    /* Setup mutex interface */
    adapter->mutex_interface.lock = cat_mutex_lock;
    adapter->mutex_interface.unlock = cat_mutex_unlock;

    /* Create recursive mutex for unsolicited event support */
    adapter->mutex = xSemaphoreCreateRecursiveMutex();
    if (!adapter->mutex) {
        LOGE("Failed to create recursive mutex");
        lisa_uart_rx_disable(adapter->uart_dev);
        free(adapter);
        return NULL;
    }

    adapter->task_handle = NULL;
    adapter->task_running = false;

    /* Store as static instance for IO callbacks */
    s_adapter = adapter;

    LOGI("cAT UART adapter initialized on %s @ %u baud",
         config->uart_device_name, (unsigned)uart_config.baudrate);

    return adapter;
}

void cat_uart_adapter_deinit(cat_uart_adapter_t *adapter)
{
    if (!adapter) {
        return;
    }

    /* Stop task if running */
    cat_uart_adapter_stop_task(adapter);

    /* Delete mutex */
    if (adapter->mutex) {
        vSemaphoreDelete(adapter->mutex);
    }

    /* Disable UART RX */
    if (adapter->uart_dev) {
        lisa_uart_rx_disable(adapter->uart_dev);
    }

    /* Clear static instance */
    if (s_adapter == adapter) {
        s_adapter = NULL;
    }

    free(adapter);

    LOGI("cAT UART adapter deinitialized");
}

const struct cat_io_interface *cat_uart_adapter_get_io(cat_uart_adapter_t *adapter)
{
    if (!adapter) {
        return NULL;
    }
    return &adapter->io_interface;
}

const struct cat_mutex_interface *cat_uart_adapter_get_mutex(cat_uart_adapter_t *adapter)
{
    if (!adapter) {
        return NULL;
    }
    return &adapter->mutex_interface;
}

int cat_uart_adapter_process(cat_uart_adapter_t *adapter, struct cat_object *cat)
{
    if (!adapter || !cat || !adapter->uart_dev) {
        return -1;
    }

    /* Run cAT service once - poll_in is called inside cat_service via cat_io_read */
    cat_status status = cat_service(cat);
    
    if (status == CAT_STATUS_ERROR) {
        LOGE("cAT service error");
        return -1;
    }

    /* If idle (no data to process), sleep to reduce CPU usage */
    if (status == CAT_STATUS_OK) {
        vTaskDelay(pdMS_TO_TICKS(100));
    }

    return 0;
}

static void cat_uart_task(void *arg)
{
    cat_uart_adapter_t *adapter = (cat_uart_adapter_t *)arg;

    while (adapter->task_running) {
        /* cat_uart_adapter_process handles sleep when idle */
        cat_uart_adapter_process(adapter, adapter->cat_obj);
    }

    adapter->task_handle = NULL;
    vTaskDelete(NULL);
}

int cat_uart_adapter_start_task(cat_uart_adapter_t *adapter,
                                 struct cat_object *cat,
                                 uint32_t stack_size,
                                 int priority)
{
    if (!adapter || !cat) {
        return -1;
    }

    if (adapter->task_running) {
        LOGW("Task already running");
        return -1;
    }

    adapter->cat_obj = cat;
    adapter->task_running = true;

    BaseType_t ret = xTaskCreate(
        cat_uart_task,
        "cat_uart",
        stack_size / sizeof(StackType_t),
        adapter,
        priority,
        &adapter->task_handle
    );

    if (ret != pdPASS) {
        LOGE("Failed to create task");
        adapter->task_running = false;
        return -1;
    }

    LOGI("cAT UART task started");
    return 0;
}

int cat_uart_adapter_stop_task(cat_uart_adapter_t *adapter)
{
    if (!adapter) {
        return -1;
    }

    if (!adapter->task_running) {
        return 0;
    }

    adapter->task_running = false;

    /* Wait for task to finish */
    while (adapter->task_handle != NULL) {
        vTaskDelay(pdMS_TO_TICKS(10));
    }

    LOGI("cAT UART task stopped");
    return 0;
}

int cat_uart_adapter_send_urc(cat_uart_adapter_t *adapter, const char *data, size_t len)
{
    if (!adapter || !data || !adapter->uart_dev) {
        return -1;
    }

    int ret = lisa_uart_write_sync(adapter->uart_dev, (const uint8_t *)data, len, 1000);
    if (ret < 0) {
        LOGE("Failed to send URC: %d", ret);
        return ret;
    }

    return (int)len;
}
