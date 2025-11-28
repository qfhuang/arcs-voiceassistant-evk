/**
 * @file qrcode_manager.c
 * @brief QR code manager implementation
 * @date 2025-11-03
 */

#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <stdbool.h>

#include "sysheap.h"
#include "lisa_log.h"
#include "lisa_mem.h"
#include "lisa_http.h"
#include "qrcode_manager.h"
#include "sysutils.h"

#define TAG "qrcode_mgr"

/* PSRAM中QR码图片缓冲区 (168x168 RGB565) */
__psram_bss__ static uint16_t g_qrcode_image_buffer[QR_IMAGE_WIDTH * QR_IMAGE_HEIGHT];

typedef struct {
    uint16_t *image_data;
    uint32_t image_size;
    bool image_valid;
    qrcode_status_e status;
    char error_message[256];
} qrcode_manager_t;

static qrcode_manager_t g_qrcode_mgr = {0};

void qrcode_manager_init(void)
{
    LISA_LOGI(TAG, "QR code manager initialized");
    g_qrcode_mgr.image_data = g_qrcode_image_buffer;
    g_qrcode_mgr.image_size = 0;
    g_qrcode_mgr.image_valid = false;
    g_qrcode_mgr.status = QR_STATUS_OFFLINE;
    memset(g_qrcode_mgr.error_message, 0, sizeof(g_qrcode_mgr.error_message));
}

/* HTTP响应数据回调 - 保存下载的图片数据 */
static void qrcode_http_data_cb(lisa_http_data_t *data)
{
    if (!data || !data->buf || data->len <= 0) {
        LISA_LOGE(TAG, "Invalid HTTP response data");
        return;
    }

    LISA_LOGI(TAG, "Received %d bytes of QR code image data", data->len);

    /* 检查数据大小是否超过PSRAM缓冲区 */
    if (data->len > QR_IMAGE_SIZE) {
        LISA_LOGW(TAG, "Image data too large (%d > %d), truncating", data->len, QR_IMAGE_SIZE);
    }

    /* 复制数据到PSRAM缓冲区 */
    uint32_t copy_size = (data->len > QR_IMAGE_SIZE) ? QR_IMAGE_SIZE : data->len;
    memcpy(g_qrcode_mgr.image_data, data->buf, copy_size);
    g_qrcode_mgr.image_size = copy_size;
    g_qrcode_mgr.image_valid = true;

    LISA_LOGI(TAG, "QR code image data saved to PSRAM, size: %u bytes", copy_size);
}

bool qrcode_manager_download_image(const char *url)
{
    if (!url) {
        LISA_LOGE(TAG, "Image URL is NULL");
        return false;
    }

    if (!g_qrcode_mgr.image_data) {
        LISA_LOGE(TAG, "Image buffer not initialized");
        return false;
    }

    /* 修改URL中的尺寸参数：w_200 -> w_168 */
    char modified_url[512] = {0};
    strncpy(modified_url, url, sizeof(modified_url) - 1);
    
    /* 查找并替换 w_200 为 w_168 */
    char *size_param = strstr(modified_url, "w_200");
    if (size_param) {
        /* 替换 w_200 为 w_168 */
        size_param[2] = '1';
        size_param[3] = '6';
        size_param[4] = '8';
        LISA_LOGI(TAG, "Modified URL: %s", modified_url);
    } else {
        LISA_LOGW(TAG, "Could not find w_200 parameter in URL, using original URL");
    }

    LISA_LOGI(TAG, "Downloading QR code image from: %s", modified_url);

    /* 设置HTTP请求 - 参考lisa_aiui.c的实现 */
    lisa_http_request_t req = {0};
    req.method = LISA_HTTP_GET;
    req.url = (uint8_t *)modified_url;
    req.timeout = 10;  /* 10秒超时 */
    req.on_data = qrcode_http_data_cb;

    LISA_LOGI(TAG, "Initializing HTTP request");
    
    /* 初始化HTTP客户端 */
    lisa_http_t *http = lisa_http_init(&req);
    if (!http) {
        LISA_LOGE(TAG, "HTTP init failed");
        return false;
    }

    /* 执行HTTP请求 */
    LISA_LOGI(TAG, "Performing HTTP GET request");
    int ret = lisa_http_perform(http);
    if (ret != LISA_HTTP_OK) {
        LISA_LOGE(TAG, "HTTP perform failed (ret=%d)", ret);
        lisa_http_cleanup(http);
        return false;
    }

    /* 清理HTTP客户端 */
    lisa_http_cleanup(http);

    /* 检查是否成功保存了图片 */
    if (!g_qrcode_mgr.image_valid || g_qrcode_mgr.image_size <= 0) {
        LISA_LOGE(TAG, "Failed to save QR code image");
        return false;
    }

    LISA_LOGI(TAG, "QR code image downloaded and saved successfully, size: %u bytes", g_qrcode_mgr.image_size);
    return true;
}

const uint16_t *qrcode_manager_get_image(uint32_t *size)
{
    if (!g_qrcode_mgr.image_valid || !g_qrcode_mgr.image_data) {
        LISA_LOGW(TAG, "QR code image not available");
        if (size) {
            *size = 0;
        }
        return NULL;
    }

    if (size) {
        *size = g_qrcode_mgr.image_size;
    }
    return g_qrcode_mgr.image_data;
}

bool qrcode_manager_has_image(void)
{
    return g_qrcode_mgr.image_valid && g_qrcode_mgr.image_data != NULL;
}

void qrcode_manager_clear_image(void)
{
    if (g_qrcode_mgr.image_data) {
        memset(g_qrcode_mgr.image_data, 0, QR_IMAGE_SIZE);
    }
    g_qrcode_mgr.image_size = 0;
    g_qrcode_mgr.image_valid = false;
    LISA_LOGI(TAG, "QR code image cleared");
}

qrcode_status_e qrcode_manager_get_status(void)
{
    return g_qrcode_mgr.status;
}

void qrcode_manager_set_status(qrcode_status_e status)
{
    g_qrcode_mgr.status = status;
    LISA_LOGI(TAG, "QR code status set to: %d", status);
}

const char *qrcode_manager_get_error_message(void)
{
    if (g_qrcode_mgr.error_message[0] == '\0') {
        return NULL;
    }
    return g_qrcode_mgr.error_message;
}

void qrcode_manager_set_error_message(const char *message)
{
    if (!message) {
        memset(g_qrcode_mgr.error_message, 0, sizeof(g_qrcode_mgr.error_message));
        return;
    }
    
    strncpy(g_qrcode_mgr.error_message, message, sizeof(g_qrcode_mgr.error_message) - 1);
    g_qrcode_mgr.error_message[sizeof(g_qrcode_mgr.error_message) - 1] = '\0';
    LISA_LOGI(TAG, "QR code error message set: %s", g_qrcode_mgr.error_message);
}
