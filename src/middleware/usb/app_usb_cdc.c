/*
 * Copyright (c) 2024, LISTENAI
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * USB CDC ACM class implementation using CherryUSB.
 *
 * Functional description:
 *  - Receives commands (START_RECORD with optional algorithm params / STOP_RECORD / QUERY_STATUS) from host
 *  - Streams PCM audio frames to host when recording
 *  - Sends MD5 hash of transferred audio on stop
 *
 * Changes from TinyUSB version:
 *  - tud_cdc_n_connected()    → g_cdc_dtr flag set via usbd_cdc_acm_set_dtr()
 *  - tud_cdc_n_read()         → data delivered via usbd_cdc_acm_bulk_out_cb +
 *                               semaphore notification to cdc_rx_task
 *  - tud_cdc_n_write()        → usbd_ep_start_write() + TX-done semaphore
 *  - tud_cdc_n_write_flush()  → removed (not needed with CherryUSB)
 */

#include "app_usb_cdc.h"
#include "cdc_protocol.h"
#include "eq_cdc_protocol.h"
#include "usbd_core.h"
#include "usbd_cdc_acm.h"

#include "FreeRTOS.h"
#include "queue.h"
#include "semphr.h"
#include "task.h"

#include "sysheap.h"
#include "sysutils.h"
#include <string.h>

#define TAG "usb_cdc"
#include "lisa_log.h"

#ifdef CONFIG_MBEDTLS
#include "mbedtls/md5.h"
typedef mbedtls_md5_context md5_ctx_t;
#else
typedef struct {
    uint32_t state[4];
    uint32_t count[2];
    uint8_t  buffer[64];
} md5_ctx_t;
#endif

/* ------------------------------------------------------------------ */
/* Constants                                                           */
/* ------------------------------------------------------------------ */
#define CDC_TASK_STACK_SIZE    (4 * configMINIMAL_STACK_SIZE)
#define CDC_RX_TASK_STACK_SIZE 4096
#define CDC_AUDIO_QUEUE_LEN    50
#define CDC_CTRL_QUEUE_LEN     16
#define CDC_PROTO_BUF_SIZE     4096
#define CDC_RX_BUF_SIZE        512
/* TX DMA bounce buffer: one HS bulk packet (512 B) in non-cached SRAM.
 * Large frames (e.g. 12800-byte PCM) are written in chunks via cdc_write_bytes(),
 * avoiding a large static buffer while keeping DMA alignment correct. */
#define CDC_TX_CHUNK_SIZE      512

/* ------------------------------------------------------------------ */
/* DMA-accessible buffers (PSRAM, 4-byte aligned)                     */
/* ------------------------------------------------------------------ */
USB_NOCACHE_RAM_SECTION USB_MEM_ALIGNX static uint8_t cdc_rx_buf[CDC_RX_BUF_SIZE];
USB_NOCACHE_RAM_SECTION USB_MEM_ALIGNX static uint8_t cdc_tx_buf[CDC_TX_CHUNK_SIZE];

/* ------------------------------------------------------------------ */
/* State                                                               */
/* ------------------------------------------------------------------ */
typedef struct {
    bool     recording;
    bool     start_pending;
    bool     stop_pending;
    bool     audio_accepting;
    bool     audio_start_cmd_pending;
    uint8_t  wakeup_sensitivity;
    bool     fan_on;
    uint32_t seq_num;
    uint32_t total_bytes;
    md5_ctx_t md5_ctx;
    bool     md5_initialized;
} cdc_internal_state_t;

static QueueHandle_t   cdc_audio_queue    = NULL;
static QueueHandle_t   cdc_ctrl_queue     = NULL;
static TaskHandle_t    cdc_send_task_hdl  = NULL;
static TaskHandle_t    cdc_rx_task_hdl    = NULL;
static cdc_internal_state_t cdc_state     = {0};
static cdc_parser_t    cdc_parser;
__psram_bss__ static uint8_t  parser_data_buf[CDC_PROTO_BUF_SIZE];

/* Semaphores for async endpoint completion */
static SemaphoreHandle_t cdc_tx_sem  = NULL; /* given from bulk_in callback */
static SemaphoreHandle_t cdc_rx_sem  = NULL; /* given from bulk_out callback */
static volatile uint32_t cdc_rx_len  = 0;

/* Connection flag (set via set_dtr callback) */
static volatile bool g_cdc_dtr = false;

/* Bus ID from init */
extern uint8_t g_usb_busid;
extern const uint8_t g_cdc_in_ep, g_cdc_out_ep;

__attribute__((weak)) int app_usb_cdc_audio_prepare_transfer(uint8_t wakeup_sensitivity, bool fan_on)
{
    (void)wakeup_sensitivity;
    (void)fan_on;
    return 0;
}

struct cdc_audio_data {
    uint8_t *data;
    uint32_t size;
};

typedef enum {
    CDC_CTRL_FRAME = 0,
    CDC_CTRL_START_EVENT,
    CDC_CTRL_STOP_EVENT,
} cdc_ctrl_type_t;
static app_usb_cdc_raw_cmd_handler_t raw_cmd_handler = NULL;

typedef struct {
    bool active;
    uint8_t buf[5];
    uint32_t len;
    uint32_t expected;
} raw_cmd_rx_state_t;

static raw_cmd_rx_state_t raw_cmd_rx = {0};
struct cdc_ctrl_msg {
    cdc_ctrl_type_t type;
    uint16_t len;
    uint8_t frame[64];
};

/* ------------------------------------------------------------------ */
/* MD5 helpers (unchanged from TinyUSB version)                       */
/* ------------------------------------------------------------------ */
static void md5_init_ctx(void)
{
#ifdef CONFIG_MBEDTLS
    mbedtls_md5_init(&cdc_state.md5_ctx);
    mbedtls_md5_starts(&cdc_state.md5_ctx);
#else
    memset(&cdc_state.md5_ctx, 0, sizeof(cdc_state.md5_ctx));
#endif
    cdc_state.md5_initialized = true;
}

static void md5_update_data(const uint8_t *data, uint32_t len)
{
    if (!cdc_state.md5_initialized) return;
#ifdef CONFIG_MBEDTLS
    mbedtls_md5_update(&cdc_state.md5_ctx, data, len);
#else
    (void)data; (void)len;
#endif
}

static void md5_finish_ctx(uint8_t output[16])
{
    if (!cdc_state.md5_initialized) {
        memset(output, 0, 16);
        return;
    }
#ifdef CONFIG_MBEDTLS
    mbedtls_md5_finish(&cdc_state.md5_ctx, output);
    mbedtls_md5_free(&cdc_state.md5_ctx);
#else
    memset(output, 0, 16);
#endif
    cdc_state.md5_initialized = false;
}

/* ------------------------------------------------------------------ */
/* TX: write arbitrary bytes to the CDC IN endpoint in 512-byte chunks*/
/*                                                                     */
/* Data is copied into the non-cached SRAM bounce buffer (cdc_tx_buf) */
/* one chunk at a time, keeping DMA coherency correct without needing  */
/* a large static buffer.                                              */
/* Returns 0 on success, -1 on error or timeout.                      */
/* ------------------------------------------------------------------ */
static int cdc_write_bytes(const uint8_t *data, uint32_t len, uint32_t timeout_ms)
{
    while (len > 0) {
        if (!g_cdc_dtr) {
            LISA_LOGW(TAG, "CDC disconnected while TX");
            return -1;
        }

        /* Take semaphore BEFORE writing: blocks until the previous transfer
         * (including any trailing ZLP) is complete.  The semaphore is given
         * back by app_usb_cdc_bulk_in_cb() once the endpoint is free.
         * This also serialises concurrent callers (cdc_rx_task + cdc_send_task). */
        if (xSemaphoreTake(cdc_tx_sem, pdMS_TO_TICKS(timeout_ms)) != pdTRUE) {
            LISA_LOGW(TAG, "CDC TX timeout (%u ms)", (unsigned int)timeout_ms);
            return -1;
        }

        uint32_t chunk = len < CDC_TX_CHUNK_SIZE ? len : CDC_TX_CHUNK_SIZE;
        memcpy(cdc_tx_buf, data, chunk);

        int ret = usbd_ep_start_write(g_usb_busid, g_cdc_in_ep, cdc_tx_buf, chunk);
        if (ret < 0) {
            LISA_LOGE(TAG, "usbd_ep_start_write failed: %d", ret);
            xSemaphoreGive(cdc_tx_sem); /* restore for next attempt */
            return -1;
        }
        /* Semaphore given back by bulk_in_cb when transfer (+ ZLP) completes */
        data += chunk;
        len  -= chunk;
    }
    return 0;
}

static bool cdc_wait_tx_idle(uint32_t timeout_ms)
{
    if (!cdc_tx_sem) return false;
    if (xSemaphoreTake(cdc_tx_sem, pdMS_TO_TICKS(timeout_ms)) != pdTRUE) {
        return false;
    }
    xSemaphoreGive(cdc_tx_sem);
    return true;
}

static int cdc_raw_send(const uint8_t *data, uint32_t len)
{
    if (!g_cdc_dtr || len == 0) return -1;
    return cdc_write_bytes(data, len, 500);
}

static int cdc_raw_send_timeout(const uint8_t *data, uint32_t len, uint32_t timeout_ms)
{
    if (!g_cdc_dtr || len == 0) return -1;
    return cdc_write_bytes(data, len, timeout_ms);
}

static bool cdc_send_frame_until_deadline(const uint8_t *frame,
                                          uint32_t len,
                                          uint32_t per_try_timeout_ms,
                                          uint32_t total_timeout_ms,
                                          const char *name)
{
    if (!frame || len == 0) return false;

    TickType_t start = xTaskGetTickCount();
    uint32_t try_cnt = 0;

    while (g_cdc_dtr) {
        try_cnt++;
        if (cdc_raw_send_timeout(frame, len, per_try_timeout_ms) == 0) {
            LISA_LOGI(TAG, "%s sent on try %u", name, (unsigned int)try_cnt);
            return true;
        }

        uint32_t elapsed_ms = (uint32_t)pdTICKS_TO_MS(xTaskGetTickCount() - start);
        if (elapsed_ms >= total_timeout_ms) {
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(30));
    }

    LISA_LOGW(TAG, "%s send timeout (%u ms)", name, (unsigned int)total_timeout_ms);
    return false;
}

static bool cdc_send_md5_with_timeout(const uint8_t md5_hash[16], uint32_t total_timeout_ms)
{
    uint8_t md5_frame[64];
    int md5_len = cdc_proto_build_md5_frame(md5_frame, sizeof(md5_frame), md5_hash);
    if (md5_len <= 0) return false;

    return cdc_send_frame_until_deadline(md5_frame, (uint32_t)md5_len,
                                         1200, total_timeout_ms, "MD5");
}

/* Drop queued audio frames on STOP so MD5 can be sent promptly. */
static void cdc_drop_pending_audio(void)
{
    struct cdc_audio_data pending;
    if (!cdc_audio_queue) return;

    while (xQueueReceive(cdc_audio_queue, &pending, 0) == pdPASS) {
        if (pending.data) {
            psram_free(pending.data);
        }
    }
}

static int cdc_queue_ctrl_frame(const uint8_t *frame, uint16_t len, TickType_t wait_ticks)
{
    struct cdc_ctrl_msg msg;

    if (!cdc_ctrl_queue || !frame || len == 0 || len > sizeof(msg.frame)) {
        return -1;
    }

    msg.type = CDC_CTRL_FRAME;
    msg.len = len;
    memcpy(msg.frame, frame, len);

    if (xQueueSend(cdc_ctrl_queue, &msg, wait_ticks) != pdPASS) {
        LISA_LOGW(TAG, "CDC ctrl queue full, drop frame");
        return -1;
    }
    return 0;
}

static int cdc_queue_start_event(TickType_t wait_ticks)
{
    struct cdc_ctrl_msg msg = {
        .type = CDC_CTRL_START_EVENT,
        .len = 0,
    };

    if (!cdc_ctrl_queue) return -1;
    if (xQueueSend(cdc_ctrl_queue, &msg, wait_ticks) != pdPASS) {
        LISA_LOGW(TAG, "CDC ctrl queue full, drop start event");
        return -1;
    }
    return 0;
}

static int cdc_queue_stop_event(TickType_t wait_ticks)
{
    struct cdc_ctrl_msg msg = {
        .type = CDC_CTRL_STOP_EVENT,
        .len = 0,
    };

    if (!cdc_ctrl_queue) return -1;
    if (xQueueSend(cdc_ctrl_queue, &msg, wait_ticks) != pdPASS) {
        LISA_LOGW(TAG, "CDC ctrl queue full, drop stop event");
        return -1;
    }
    return 0;
}

static int cdc_build_cmd_request_frame(uint8_t *buffer,
                                       uint32_t buffer_size,
                                       cdc_cmd_id_t cmd_id,
                                       const uint8_t *params,
                                       uint32_t params_len)
{
    uint8_t payload[CDC_PROTO_MAX_CMD_DATA_SIZE];
    cdc_frame_t frame;
    uint32_t payload_len = 1U + params_len;

    if (buffer == NULL || payload_len > sizeof(payload)) {
        return -1;
    }

    payload[0] = (uint8_t)cmd_id;
    if (params != NULL && params_len > 0U) {
        memcpy(&payload[1], params, params_len);
    }

    if (cdc_proto_build_frame(&frame, CDC_TYPE_CMD_REQUEST, payload, payload_len) != 0) {
        return -1;
    }

    return cdc_proto_serialize_frame(&frame, buffer, buffer_size);
}

static bool cdc_send_audio_transfer_start_cmd(void)
{
    uint8_t cmd_frame[64];
    int cmd_len = cdc_build_cmd_request_frame(cmd_frame,
                                              sizeof(cmd_frame),
                                              CDC_CMD_START_AUDIO_TRANSFER,
                                              NULL,
                                              0);
    if (cmd_len <= 0) {
        return false;
    }

    return cdc_send_frame_until_deadline(cmd_frame,
                                         (uint32_t)cmd_len,
                                         800,
                                         3000,
                                         "AUDIO_TRANSFER_START");
}

/* ------------------------------------------------------------------ */
/* TX: send audio frame (header + PCM + checksum)                     */
/*                                                                     */
/* Streams header, PCM payload, and checksum byte sequentially via    */
/* cdc_write_bytes() — no large intermediate buffer needed.           */
/* ------------------------------------------------------------------ */
static int send_audio_frame(uint32_t seq_num, const uint8_t *pcm, uint32_t pcm_len)
{
    if (!g_cdc_dtr) return -1;

    uint8_t header_buf[11];
    int header_len = cdc_proto_build_audio_header(header_buf, sizeof(header_buf),
                                                   seq_num, pcm_len);
    if (header_len <= 0) return -1;

    if (cdc_write_bytes(header_buf, (uint32_t)header_len, 120) != 0) return -1;
    if (cdc_write_bytes(pcm, pcm_len, 120) != 0) return -1;

    uint8_t checksum = 0x00;
    if (cdc_write_bytes(&checksum, 1, 120) != 0) return -1;

    return 0;
}

static uint32_t raw_cmd_expected_len(uint8_t cmd)
{
    switch (cmd) {
    case 0xA1:
    case 0xA2:
    case 0xA3:
        return 2;
    case 0xA4:
    case 0xA6:
    case 0xA7:
        return 1;
    case 0xA5:
        return 5;
    default:
        return 0;
    }
}

static bool raw_cmd_is_supported(uint8_t cmd)
{
    return raw_cmd_expected_len(cmd) != 0;
}

static void raw_cmd_dispatch(void)
{
    if (raw_cmd_handler != NULL && raw_cmd_rx.len == raw_cmd_rx.expected) {
        raw_cmd_handler(raw_cmd_rx.buf, raw_cmd_rx.len);
    }

    memset(&raw_cmd_rx, 0, sizeof(raw_cmd_rx));
}

static void raw_cmd_consume_byte(uint8_t byte)
{
    if (!raw_cmd_rx.active) {
        return;
    }

    if (raw_cmd_rx.len >= sizeof(raw_cmd_rx.buf)) {
        memset(&raw_cmd_rx, 0, sizeof(raw_cmd_rx));
        return;
    }

    raw_cmd_rx.buf[raw_cmd_rx.len++] = byte;
    if (raw_cmd_rx.len == raw_cmd_rx.expected) {
        raw_cmd_dispatch();
    }
}

/* ------------------------------------------------------------------ */
/* Command handling                                                   */
/* ------------------------------------------------------------------ */
static void handle_command(const cdc_frame_t *frame)
{
    if (!frame || !frame->data || frame->header.length < 1) return;

    const cdc_cmd_request_t *cmd = (const cdc_cmd_request_t *)frame->data;
    uint32_t params_len = frame->header.length - 1U;
    uint8_t resp_buf[64];
    int     resp_len = 0;

    LISA_LOGI(TAG, "CMD 0x%02X", cmd->cmd_id);

    switch (cmd->cmd_id) {
    case CDC_CMD_START_RECORD:
        if (!cdc_state.recording && !cdc_state.start_pending && !cdc_state.stop_pending) {
            uint8_t wakeup_sensitivity = CDC_WAKEUP_SENSITIVITY_DEFAULT;
            uint8_t fan_state = CDC_ALGO_FAN_STATE_DEFAULT;

            if (params_len > 2U) {
                LISA_LOGW(TAG, "START_RECORD invalid params len: %u", (unsigned int)params_len);
                resp_len = cdc_proto_build_cmd_response(resp_buf, sizeof(resp_buf),
                               CDC_CMD_START_RECORD, CDC_STATUS_ERROR, NULL, 0);
                break;
            }

            if (params_len >= 1U) {
                wakeup_sensitivity = cmd->params[0];
                if (wakeup_sensitivity > CDC_WAKEUP_SENSITIVITY_MAX) {
                    LISA_LOGW(TAG, "START_RECORD invalid sensitivity: %u",
                              (unsigned int)wakeup_sensitivity);
                    resp_len = cdc_proto_build_cmd_response(resp_buf, sizeof(resp_buf),
                                   CDC_CMD_START_RECORD, CDC_STATUS_ERROR, NULL, 0);
                    break;
                }
            }

            if (params_len == 2U) {
                fan_state = cmd->params[1];
                if (fan_state > CDC_ALGO_FAN_STATE_MAX) {
                    LISA_LOGW(TAG, "START_RECORD invalid fan state: %u",
                              (unsigned int)fan_state);
                    resp_len = cdc_proto_build_cmd_response(resp_buf, sizeof(resp_buf),
                                   CDC_CMD_START_RECORD, CDC_STATUS_ERROR, NULL, 0);
                    break;
                }
            }

            cdc_state.recording = true;
            cdc_state.start_pending = true;
            cdc_state.audio_accepting = false;
            cdc_state.audio_start_cmd_pending = false;
            cdc_state.wakeup_sensitivity = wakeup_sensitivity;
            cdc_state.fan_on = (fan_state == CDC_ALGO_FAN_STATE_ON);
            LISA_LOGI(TAG, "START_RECORD wakeup sensitivity=%u fan_on=%u",
                      (unsigned int)wakeup_sensitivity,
                      (unsigned int)cdc_state.fan_on);
            cdc_state.seq_num = 0;
            cdc_state.total_bytes = 0;
            md5_init_ctx();
            cdc_drop_pending_audio();
            if (cdc_queue_start_event(pdMS_TO_TICKS(100)) != 0) {
                uint8_t md5_hash[16];

                md5_finish_ctx(md5_hash);
                cdc_state.recording = false;
                cdc_state.start_pending = false;
                resp_len = cdc_proto_build_cmd_response(resp_buf, sizeof(resp_buf),
                               CDC_CMD_START_RECORD, CDC_STATUS_BUSY, NULL, 0);
            } else {
                resp_len = 0;
            }
        } else {
            resp_len = cdc_proto_build_cmd_response(resp_buf, sizeof(resp_buf),
                           CDC_CMD_START_RECORD, CDC_STATUS_BUSY, NULL, 0);
        }
        break;

    case CDC_CMD_STOP_RECORD:
        if (cdc_state.stop_pending) {
            resp_len = cdc_proto_build_cmd_response(resp_buf, sizeof(resp_buf),
                           CDC_CMD_STOP_RECORD, CDC_STATUS_BUSY, NULL, 0);
        } else if (cdc_state.recording) {
            bool was_start_pending = cdc_state.start_pending;
            bool was_audio_accepting = cdc_state.audio_accepting;
            bool was_audio_start_cmd_pending = cdc_state.audio_start_cmd_pending;

            cdc_state.recording = false;
            cdc_state.start_pending = false;
            cdc_state.audio_accepting = false;
            cdc_state.audio_start_cmd_pending = false;
            cdc_state.stop_pending = true;
            /* cdc_send_task handles STOP close sequence:
             * drop pending audio -> send MD5 -> send STOP-OK response. */
            if (cdc_queue_stop_event(pdMS_TO_TICKS(100)) != 0) {
                cdc_state.recording = true;
                cdc_state.start_pending = was_start_pending;
                cdc_state.audio_accepting = was_audio_accepting;
                cdc_state.audio_start_cmd_pending = was_audio_start_cmd_pending;
                cdc_state.stop_pending = false;
                resp_len = cdc_proto_build_cmd_response(resp_buf, sizeof(resp_buf),
                               CDC_CMD_STOP_RECORD, CDC_STATUS_BUSY, NULL, 0);
            } else {
                LISA_LOGI(TAG, "STOP event queued");
                resp_len = 0;
            }
        } else {
            resp_len = cdc_proto_build_cmd_response(resp_buf, sizeof(resp_buf),
                           CDC_CMD_STOP_RECORD, CDC_STATUS_ERROR, NULL, 0);
        }
        break;

    case CDC_CMD_QUERY_STATUS:
        resp_len = cdc_proto_build_status_response(resp_buf, sizeof(resp_buf),
                       cdc_state.recording ? CDC_STATE_RECORDING : CDC_STATE_IDLE,
                       cdc_state.total_bytes, cdc_state.seq_num);
        break;

    default:
        resp_len = cdc_proto_build_cmd_response(resp_buf, sizeof(resp_buf),
                       cmd->cmd_id, CDC_STATUS_UNSUPPORTED, NULL, 0);
        break;
    }

    if (resp_len > 0) cdc_queue_ctrl_frame(resp_buf, (uint16_t)resp_len, pdMS_TO_TICKS(100));
}

/* ------------------------------------------------------------------ */
/* Tasks                                                               */
/* ------------------------------------------------------------------ */
static void cdc_rx_task(void *param)
{
    (void)param;
    LISA_LOGI(TAG, "CDC RX task started");

    while (1) {
        /* Wait for data from bulk_out callback */
        if (xSemaphoreTake(cdc_rx_sem, portMAX_DELAY) != pdTRUE) continue;
        uint32_t count = cdc_rx_len;

        for (uint32_t i = 0; i < count; i++) {
            if (eq_cdc_protocol_rx_active()) {
                eq_cdc_protocol_rx_byte(cdc_rx_buf[i]);
                continue;
            }

            if (raw_cmd_rx.active) {
                raw_cmd_consume_byte(cdc_rx_buf[i]);
                continue;
            }

            if (cdc_parser.state == CDC_PARSE_MAGIC1 &&
                eq_cdc_protocol_try_start(cdc_rx_buf[i])) {
                continue;
            }

            if (cdc_parser.state == CDC_PARSE_MAGIC1 &&
                raw_cmd_is_supported(cdc_rx_buf[i])) {
                raw_cmd_rx.active = true;
                raw_cmd_rx.buf[0] = cdc_rx_buf[i];
                raw_cmd_rx.len = 1;
                raw_cmd_rx.expected = raw_cmd_expected_len(cdc_rx_buf[i]);
                if (raw_cmd_rx.expected == raw_cmd_rx.len) {
                    raw_cmd_dispatch();
                }
                continue;
            }

            cdc_frame_t frame;
            int ret = cdc_proto_parse_byte(&cdc_parser, cdc_rx_buf[i], &frame);

            if (ret == 1) {
                if (frame.header.type == CDC_TYPE_CMD_REQUEST) {
                    handle_command(&frame);
                }
            } else if (ret < 0) {
                LISA_LOGW(TAG, "Frame parse error");
            }
        }

        /* Re-arm RX */
        usbd_ep_start_read(g_usb_busid, g_cdc_out_ep,
                           cdc_rx_buf, sizeof(cdc_rx_buf));
    }
}

static void cdc_send_task(void *param)
{
    (void)param;
    struct cdc_audio_data audio;
    struct cdc_ctrl_msg ctrl;
    LISA_LOGI(TAG, "CDC send task started");

    while (1) {
        /* Control path has priority to guarantee STOP/MD5 closing sequence. */
        if (xQueueReceive(cdc_ctrl_queue, &ctrl, 0) == pdPASS) {
            if (ctrl.type == CDC_CTRL_START_EVENT) {
                uint8_t start_resp[64];
                int start_resp_len = cdc_proto_build_cmd_response(start_resp,
                                                                  sizeof(start_resp),
                                                                  CDC_CMD_START_RECORD,
                                                                  CDC_STATUS_OK,
                                                                  NULL,
                                                                  0);

                if (start_resp_len > 0) {
                    (void)cdc_send_frame_until_deadline(start_resp,
                                                        (uint32_t)start_resp_len,
                                                        800,
                                                        3000,
                                                        "START response");
                }

                if (!cdc_state.recording) {
                    continue;
                }

                cdc_drop_pending_audio();
                if (!cdc_wait_tx_idle(2000)) {
                    LISA_LOGW(TAG, "CDC TX still busy before audio source restart");
                }

                if (app_usb_cdc_audio_prepare_transfer(cdc_state.wakeup_sensitivity,
                                                       cdc_state.fan_on) != 0) {
                    uint8_t md5_hash[16];

                    LISA_LOGE(TAG, "audio source prepare failed");
                    cdc_drop_pending_audio();
                    md5_finish_ctx(md5_hash);
                    cdc_state.recording = false;
                    cdc_state.start_pending = false;
                    cdc_state.audio_accepting = false;
                    cdc_state.audio_start_cmd_pending = false;
                    continue;
                }

                if (cdc_state.recording) {
                    cdc_state.start_pending = false;
                    cdc_state.audio_accepting = true;
                    cdc_state.audio_start_cmd_pending = true;
                    LISA_LOGI(TAG, "audio source restarted, wait first frame");
                }
            } else if (ctrl.type == CDC_CTRL_STOP_EVENT) {
                LISA_LOGI(TAG, "STOP closeout begin");
                cdc_drop_pending_audio();

                /* Wait for possible in-flight audio TX to finish before MD5 closeout.
                 * If host side is not consuming data, this may time out. */
                if (!cdc_wait_tx_idle(2000)) {
                    LISA_LOGW(TAG, "CDC TX still busy before MD5 closeout");
                }

                /* Ensure mbedtls context is released even when link is closed. */
                uint8_t md5_hash[16];
                uint8_t stop_resp[64];
                int stop_resp_len;
                cdc_status_t stop_status = CDC_STATUS_OK;
                md5_finish_ctx(md5_hash);
                if (!cdc_send_md5_with_timeout(md5_hash, 15000)) {
                    LISA_LOGW(TAG, "send MD5 failed (host may be closed)");
                    stop_status = CDC_STATUS_ERROR;
                }

                stop_resp_len = cdc_proto_build_cmd_response(stop_resp, sizeof(stop_resp),
                                CDC_CMD_STOP_RECORD, stop_status, NULL, 0);
                if (stop_resp_len > 0) {
                    if (cdc_send_frame_until_deadline(stop_resp, (uint32_t)stop_resp_len,
                                                      800, 8000, "STOP response")) {
                        LISA_LOGI(TAG, "STOP response sent, status=%u", (unsigned int)stop_status);
                    } else {
                        LISA_LOGW(TAG, "STOP response send failed, status=%u", (unsigned int)stop_status);
                    }
                }
                cdc_state.stop_pending = false;
                cdc_state.start_pending = false;
                cdc_state.audio_accepting = false;
                cdc_state.audio_start_cmd_pending = false;
            } else if (ctrl.type == CDC_CTRL_FRAME && ctrl.len > 0) {
                cdc_raw_send(ctrl.frame, ctrl.len);
            }
            continue;
        }

        if (xQueueReceive(cdc_audio_queue, &audio, pdMS_TO_TICKS(20)) != pdPASS) continue;

        if (!audio.data || !g_cdc_dtr || !cdc_state.recording) {
            psram_free(audio.data);
            continue;
        }

        if (cdc_state.start_pending || !cdc_state.audio_accepting) {
            psram_free(audio.data);
            continue;
        }

        if (cdc_state.audio_start_cmd_pending) {
            if (!cdc_send_audio_transfer_start_cmd()) {
                psram_free(audio.data);
                continue;
            }
            cdc_state.audio_start_cmd_pending = false;
        }

        if (send_audio_frame(cdc_state.seq_num, audio.data, audio.size) == 0) {
            md5_update_data(audio.data, audio.size);
            cdc_state.seq_num++;
            cdc_state.total_bytes += audio.size;
        }
        psram_free(audio.data);
    }
}

/* ------------------------------------------------------------------ */
/* CherryUSB CDC callbacks                                             */
/* ------------------------------------------------------------------ */

/* Called from USB ISR when bulk OUT data arrives */
void app_usb_cdc_bulk_out_cb(uint8_t busid, uint8_t ep, uint32_t nbytes)
{
    (void)busid; (void)ep;
    BaseType_t woken = pdFALSE;
    cdc_rx_len = nbytes;
    if (cdc_rx_sem) {
        xSemaphoreGiveFromISR(cdc_rx_sem, &woken);
    }
    portYIELD_FROM_ISR(woken);
    /* NOTE: do NOT restart read here - cdc_rx_task does it after processing */
}

/* Called from USB ISR when bulk IN transfer completes */
void app_usb_cdc_bulk_in_cb(uint8_t busid, uint8_t ep, uint32_t nbytes)
{
    (void)nbytes;
    /* If a ZLP is needed (exact multiple of MPS), send it */
    if (nbytes && (nbytes % usbd_get_ep_mps(busid, ep)) == 0) {
        usbd_ep_start_write(busid, ep, NULL, 0);
        return; /* ZLP completion will trigger this callback again */
    }
    BaseType_t woken = pdFALSE;
    if (cdc_tx_sem) {
        xSemaphoreGiveFromISR(cdc_tx_sem, &woken);
    }
    portYIELD_FROM_ISR(woken);
}

/* Called when host sets DTR line (connection indication) */
void usbd_cdc_acm_set_dtr(uint8_t busid, uint8_t intf, bool dtr)
{
    (void)busid; (void)intf;
    g_cdc_dtr = dtr;
    LISA_LOGI(TAG, "CDC DTR: %s", dtr ? "connected" : "disconnected");
    if (!dtr) {
        cdc_state.recording = false;
        cdc_state.start_pending = false;
        cdc_state.stop_pending = false;
        cdc_state.audio_accepting = false;
        cdc_state.audio_start_cmd_pending = false;
    }
}

/* ------------------------------------------------------------------ */
/* Events from app_usb.c                                               */
/* ------------------------------------------------------------------ */
void app_usb_cdc_on_configured(uint8_t busid)
{
    /* Kick off first RX read */
    usbd_ep_start_read(busid, g_cdc_out_ep, cdc_rx_buf, sizeof(cdc_rx_buf));
}

void app_usb_cdc_on_reset(void)
{
    g_cdc_dtr = false;
    cdc_state.recording = false;
    cdc_state.start_pending = false;
    cdc_state.stop_pending = false;
    cdc_state.audio_accepting = false;
    cdc_state.audio_start_cmd_pending = false;
}

/* ------------------------------------------------------------------ */
/* Public API                                                          */
/* ------------------------------------------------------------------ */
int app_usb_cdc_init(void)
{
    cdc_tx_sem = xSemaphoreCreateBinary();
    cdc_rx_sem = xSemaphoreCreateBinary();
    if (!cdc_tx_sem || !cdc_rx_sem) {
        LISA_LOGE(TAG, "Failed to create CDC semaphores");
        return -1;
    }
    /* Seed TX semaphore so first send does not block immediately */
    xSemaphoreGive(cdc_tx_sem);

    if (cdc_proto_parser_init(&cdc_parser, parser_data_buf,
                              sizeof(parser_data_buf)) != 0) {
        LISA_LOGE(TAG, "Parser init failed");
        return -1;
    }
    eq_cdc_protocol_init();
    memset(&cdc_state, 0, sizeof(cdc_state));
    cdc_state.wakeup_sensitivity = CDC_WAKEUP_SENSITIVITY_DEFAULT;
    cdc_state.fan_on = (CDC_ALGO_FAN_STATE_DEFAULT == CDC_ALGO_FAN_STATE_ON);

    cdc_audio_queue = xQueueCreate(CDC_AUDIO_QUEUE_LEN, sizeof(struct cdc_audio_data));
    cdc_ctrl_queue = xQueueCreate(CDC_CTRL_QUEUE_LEN, sizeof(struct cdc_ctrl_msg));
    if (!cdc_audio_queue || !cdc_ctrl_queue) {
        LISA_LOGE(TAG, "Failed to create CDC audio queue");
        return -1;
    }

    if (xTaskCreate(cdc_send_task, "cdc_send", CDC_TASK_STACK_SIZE,
                    NULL, configMAX_PRIORITIES - 2,
                    &cdc_send_task_hdl) != pdPASS) {
        LISA_LOGE(TAG, "Failed to create CDC send task");
        return -1;
    }

    if (xTaskCreate(cdc_rx_task, "cdc_rx", CDC_RX_TASK_STACK_SIZE,
                    NULL, configMAX_PRIORITIES - 1,
                    &cdc_rx_task_hdl) != pdPASS) {
        LISA_LOGE(TAG, "Failed to create CDC RX task");
        return -1;
    }

    LISA_LOGI(TAG, "USB CDC initialized (CherryUSB)");
    return 0;
}

int app_usb_cdc_register_raw_cmd_handler(app_usb_cdc_raw_cmd_handler_t handler)
{
    raw_cmd_handler = handler;
    return 0;
}

int app_usb_cdc_send_raw(const uint8_t *data, uint32_t len)
{
    if (data == NULL || len == 0) {
        return -1;
    }

    return cdc_raw_send(data, len);
}


/**
 * @brief Write audio data to CDC interface
 */
int app_usb_cdc_audio_write(uint8_t *data, uint32_t datalen)
{
    if (!cdc_audio_queue || data == NULL || datalen == 0 ||
        !cdc_state.recording ||
        cdc_state.start_pending || !cdc_state.audio_accepting) {
        return -1;
    }

    struct cdc_audio_data audio = { .size = datalen };
    audio.data = psram_malloc(datalen);
    if (!audio.data) {
        LISA_LOGE(TAG, "psram_malloc failed");
        return -1;
    }
    memcpy(audio.data, data, datalen);

    if (xQueueSend(cdc_audio_queue, &audio, pdMS_TO_TICKS(10)) != pdPASS) {
        psram_free(audio.data);
        LISA_LOGW(TAG, "CDC audio queue full, dropping frame");
        return -1;
    }
    return 0;
}

int app_usb_cdc_send_md5(const uint8_t *md5)
{
    if (!md5) return -1;

    uint8_t frame_buf[64];
    int len = cdc_proto_build_md5_frame(frame_buf, sizeof(frame_buf), md5);
    if (len > 0) {
        LISA_LOGI(TAG, "Sending MD5: %02X%02X%02X%02X...",
            md5[0], md5[1], md5[2], md5[3]);
        
        return cdc_raw_send(frame_buf, (uint32_t)len);
    }
    return -1;
}

bool app_usb_cdc_is_recording(void)
{
    return cdc_state.recording;
}

uint32_t app_usb_cdc_get_total_bytes(void)
{
    return cdc_state.total_bytes;
}

uint32_t app_usb_cdc_get_seq_num(void)
{
    return cdc_state.seq_num;
}
