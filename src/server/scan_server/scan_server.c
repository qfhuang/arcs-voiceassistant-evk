/*
 * Copyright (c) 2025 Listenai Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include <lisa_device.h>
#include "lisa_gpio.h"
#include "pinmux.h"

#include "FreeRTOS.h"
#include "task.h"
#include "semphr.h"

#include "pdk_msg.h"
#include "app_datas.h"

#include "app_usb_cdc.h"
#include "scan_server.h"
#include "scan_calib.h"
#include "scan_cv.h"
#include "scan_light.h"
#include "scan_translation.h"
#include "scan_xtts.h"
#include "language_detect/language_detect.h"
#include "xtts/acomp_xtts.h"
#include "translation/acomp_translation.h"
#include "sys_init.h"

#define TAG "scan_server"
#include "lisa_log.h"

typedef enum {
    SCAN_RUNTIME_NORMAL = 0,
    SCAN_RUNTIME_CALIBRATION,
} scan_runtime_mode_t;

/* State definitions */
typedef enum {
    SCAN_STATE_IDLE = 0,
    SCAN_STATE_SCANNING,
    SCAN_STATE_OCR_DONE,
    SCAN_STATE_MULTILINE_WAITING,     /* 多行模式等待下一次扫描 */
    SCAN_STATE_TTS_ORIGINAL,
    SCAN_STATE_TTS_ORIGINAL_PLAYING,
    SCAN_STATE_TRANSLATING,
    SCAN_STATE_TRANSLATION_DONE,
    SCAN_STATE_TTS_TRANSLATED,
    SCAN_STATE_TTS_TRANSLATED_PLAYING,
    SCAN_STATE_DONE,
    SCAN_STATE_ERROR
} scan_state_t;

typedef enum {
    SCAN_CALIB_IDLE = 0,
    SCAN_CALIB_STREAMING,
    SCAN_CALIB_ERROR,
} scan_calib_state_t;

/* Error codes */
typedef enum {
    SCAN_ERR_NONE = 0,
    SCAN_ERR_CV_INIT_FAILED,
    SCAN_ERR_OCR_FAILED,
    SCAN_ERR_XTTS_INIT_FAILED,
    SCAN_ERR_TTS_FAILED,
    SCAN_ERR_TRANSLATION_INIT_FAILED,
    SCAN_ERR_TRANSLATION_FAILED,
    SCAN_ERR_CALIB_FAILED,
} scan_error_t;

/* Task configuration */
#define SCAN_SERVER_STACK_SIZE  4096
#define SCAN_SERVER_PRIORITY    5

static struct {
    scan_runtime_mode_t runtime_mode;
    scan_state_t state;
    scan_calib_state_t calib_state;
    scan_error_t error;
    bool abort_flag;
    bool stop_flag;
    bool pending_enter_calibration;
    bool multiline_clear_before_append;
    uint8_t tool_scan_mode_value;
    uint32_t multiline_timeout_ms;    /* 多行等待超时，默认 1000ms */
    scan_cutline_image_cb_t cutline_cb;        /* 切行图片回调 */
    void *cutline_cb_user_data;                /* 回调用户数据 */
    SemaphoreHandle_t state_sem;
    TaskHandle_t task_handle;
} g_scan_server = {
    .runtime_mode = SCAN_RUNTIME_NORMAL,
    .state = SCAN_STATE_IDLE,
    .calib_state = SCAN_CALIB_IDLE,
    .error = SCAN_ERR_NONE,
    .abort_flag = false,
    .stop_flag = false,
    .pending_enter_calibration = false,
    .multiline_clear_before_append = false,
    .tool_scan_mode_value = SCAN_CALIB_MODE_MULTILINE,
    .multiline_timeout_ms = 1000,     /* 默认 1s */
    .cutline_cb = NULL,
    .cutline_cb_user_data = NULL,
};

/* Forward declarations */
static void scan_server_task(void *param);
static int scan_server_handle_calib_usb_cmd(const uint8_t *data, uint32_t len);
static void scan_server_enter_calibration_mode(void);
static void scan_server_exit_calibration_mode(void);
static bool scan_server_normal_flow_active(void);

static int16_t decode_s16_le(const uint8_t *data)
{
    return (int16_t)((uint16_t)data[0] | ((uint16_t)data[1] << 8));
}

static bool scan_server_normal_flow_active(void)
{
    return g_scan_server.runtime_mode == SCAN_RUNTIME_NORMAL &&
           g_scan_server.state != SCAN_STATE_IDLE &&
           g_scan_server.state != SCAN_STATE_DONE &&
           g_scan_server.state != SCAN_STATE_ERROR;
}

static void scan_server_enter_calibration_mode(void)
{
    int ret;

    scan_calib_stop_streaming();
    g_scan_server.runtime_mode = SCAN_RUNTIME_CALIBRATION;
    g_scan_server.calib_state = SCAN_CALIB_IDLE;
    g_scan_server.pending_enter_calibration = false;
    g_scan_server.abort_flag = false;
    g_scan_server.stop_flag = false;
    g_scan_server.multiline_clear_before_append = false;
    g_scan_server.state = SCAN_STATE_IDLE;
    g_scan_server.error = SCAN_ERR_NONE;

    ret = scan_calib_activate();
    if (ret != 0) {
        LISA_LOGW(TAG, "scan_calib_activate failed: %d", ret);
        g_scan_server.calib_state = SCAN_CALIB_ERROR;
    }
}

static void scan_server_exit_calibration_mode(void)
{
    scan_calib_stop_streaming();

    g_scan_server.runtime_mode = SCAN_RUNTIME_NORMAL;
    g_scan_server.calib_state = SCAN_CALIB_IDLE;
    g_scan_server.pending_enter_calibration = false;
    g_scan_server.abort_flag = false;
    g_scan_server.stop_flag = false;
    g_scan_server.multiline_clear_before_append = false;
    g_scan_server.state = SCAN_STATE_IDLE;
    g_scan_server.error = SCAN_ERR_NONE;
}

/* ============================================================================
 * Section 2: Message Handlers
 * ============================================================================ */

static void on_scan_start(void *unused, uint32_t msg_id, void *data, uint32_t len, void *user_data)
{
    (void)unused;
    (void)msg_id;
    (void)data;
    (void)len;
    (void)user_data;

    g_scan_server.abort_flag = false;
    g_scan_server.stop_flag = false;
    g_scan_server.error = SCAN_ERR_NONE;

    if (g_scan_server.runtime_mode == SCAN_RUNTIME_CALIBRATION) {
        LISA_LOGI(TAG, "Calibration stream start requested");

        g_scan_server.calib_state = SCAN_CALIB_STREAMING;
        xSemaphoreGive(g_scan_server.state_sem);
        return;
    }

    LISA_LOGI(TAG, "Scan start requested (state=%d, stop=%d, abort=%d, runtime=%d)",
              g_scan_server.state, g_scan_server.stop_flag,
              g_scan_server.abort_flag, g_scan_server.runtime_mode);

    /* 多行等待中：正常继续下一行扫描 */
    if (g_scan_server.state == SCAN_STATE_MULTILINE_WAITING) {
        LISA_LOGI(TAG, "Multiline: new scan line");
        g_scan_server.state = SCAN_STATE_SCANNING;
        xSemaphoreGive(g_scan_server.state_sem);
        return;
    }

    /* 打断：TTS 原文阶段 */
    if (g_scan_server.state == SCAN_STATE_TTS_ORIGINAL ||
        g_scan_server.state == SCAN_STATE_TTS_ORIGINAL_PLAYING) {
        LISA_LOGI(TAG, "Interrupting TTS original");
        
        scan_xtts_abort();
        g_scan_server.abort_flag = true;
        return;
    }

    /* 打断：翻译阶段 */
    if (g_scan_server.state == SCAN_STATE_TRANSLATING) {
        LISA_LOGI(TAG, "Interrupting translation");
        acomp_translation_stop();
        g_scan_server.abort_flag = true;
        return;
    }

    /* 打断：翻译完成后 / TTS 译文阶段 */
    if (g_scan_server.state == SCAN_STATE_TRANSLATION_DONE ||
        g_scan_server.state == SCAN_STATE_TTS_TRANSLATED ||
        g_scan_server.state == SCAN_STATE_TTS_TRANSLATED_PLAYING) {
        LISA_LOGI(TAG, "Interrupting TTS translated");
        acomp_xtts_stop();
        scan_xtts_abort();
        g_scan_server.abort_flag = true;
        return;
    }

    /* 正常启动扫描（IDLE 或其他非活跃状态） */
    g_scan_server.state = SCAN_STATE_SCANNING;
    g_scan_server.multiline_clear_before_append =
        (g_scan_server.tool_scan_mode_value == SCAN_CALIB_MODE_MULTILINE);

    xSemaphoreGive(g_scan_server.state_sem);
}

static void on_scan_stop(void *unused, uint32_t msg_id, void *data, uint32_t len, void *user_data)
{
    (void)unused;
    (void)msg_id;
    (void)data;
    (void)len;
    (void)user_data;

    if (g_scan_server.runtime_mode == SCAN_RUNTIME_CALIBRATION) {
        LISA_LOGI(TAG, "Calibration stream stop requested");
        scan_calib_stop_streaming();
        g_scan_server.calib_state = SCAN_CALIB_IDLE;
        xSemaphoreGive(g_scan_server.state_sem);
        return;
    }

    LISA_LOGI(TAG, "Scan stop requested (state=%d, stop=%d, abort=%d, runtime=%d)",
              g_scan_server.state, g_scan_server.stop_flag,
              g_scan_server.abort_flag, g_scan_server.runtime_mode);
    g_scan_server.stop_flag = true;
    xSemaphoreGive(g_scan_server.state_sem);
}

static void on_scan_abort(void *unused, uint32_t msg_id, void *data, uint32_t len, void *user_data)
{
    (void)unused;
    (void)msg_id;
    (void)data;
    (void)len;
    (void)user_data;

    if (g_scan_server.runtime_mode == SCAN_RUNTIME_CALIBRATION) {
        LISA_LOGI(TAG, "Calibration stream abort requested");
        scan_calib_stop_streaming();
        g_scan_server.calib_state = SCAN_CALIB_IDLE;
        g_scan_server.abort_flag = false;
        xSemaphoreGive(g_scan_server.state_sem);
        return;
    }

    LISA_LOGI(TAG, "Scan abort requested");
    g_scan_server.abort_flag = true;
    xSemaphoreGive(g_scan_server.state_sem);
}

/* ============================================================================
 * Section 3: Calibration Command Handling
 * ============================================================================ */

static int scan_server_handle_calib_usb_cmd(const uint8_t *data, uint32_t len)
{
    bool calibration_active;
    bool apply_now;
    uint8_t cmd;

    if (data == NULL || len == 0) {
        return -1;
    }

    cmd = data[0];
    calibration_active = g_scan_server.runtime_mode == SCAN_RUNTIME_CALIBRATION;
    apply_now = calibration_active && !g_scan_server.pending_enter_calibration;

    switch (cmd) {
    case SCAN_CALIB_CMD_SET_MODE:
        if (len != 2) {
            return -1;
        }

        if (data[1] == SCAN_CALIB_MODE_DEBUG || data[1] == SCAN_CALIB_MODE_ADJUST) {
            if (calibration_active) {
                scan_server_enter_calibration_mode();
            } else if (scan_server_normal_flow_active()) {
                g_scan_server.pending_enter_calibration = true;
            } else {
                scan_server_enter_calibration_mode();
            }
            xSemaphoreGive(g_scan_server.state_sem);
            return 0;
        }

        if (data[1] == SCAN_CALIB_MODE_SINGLELINE ||
            data[1] == SCAN_CALIB_MODE_MULTILINE) {
            g_scan_server.tool_scan_mode_value = data[1];
            g_scan_server.pending_enter_calibration = false;
            if (calibration_active) {
                scan_server_exit_calibration_mode();
            }
            xSemaphoreGive(g_scan_server.state_sem);
            return 0;
        }
        return -1;

    case SCAN_CALIB_CMD_SET_BRIGHTNESS:
        if (len != 2) {
            return -1;
        }
        return scan_calib_set_brightness(data[1]);

    case SCAN_CALIB_CMD_ADJUST_COORD:
        if (len != 2) {
            return -1;
        }
        if (scan_calib_adjust_coord(data[1], apply_now) != 0) {
            LISA_LOGW(TAG, "scan_calib_adjust_coord failed");
        }
        return scan_calib_send_coord_response();

    case SCAN_CALIB_CMD_GET_COORD:
        if (len != 1) {
            return -1;
        }
        return scan_calib_send_coord_response();

    case SCAN_CALIB_CMD_SET_COORD:
        if (len != 5) {
            return -1;
        }
        return scan_calib_set_coord(decode_s16_le(&data[1]),
                                    decode_s16_le(&data[3]),
                                    apply_now);

    case SCAN_CALIB_CMD_SAVE_PARAMS: {
        if (len != 1) {
            return -1;
        }
        int save_ret = scan_calib_save_params();
        return scan_calib_send_save_result(save_ret == 0);
    }

    case SCAN_CALIB_CMD_GET_BRIGHTNESS:
        if (len != 1) {
            return -1;
        }
        return scan_calib_send_brightness_response();

    default:
        return -1;
    }
}

/* ============================================================================
 * Section 4: State Handlers
 * ============================================================================ */

static void abort_enter_new_scan(void)
{
    struct app_datas *datas = get_app_datas();
    if (datas) {
        datas->scan_ocr_text[0] = '\0';
        datas->scan_translation_text[0] = '\0';
    }

    /* Check if user requested stop during abort handling */
    if (g_scan_server.stop_flag) {
        LISA_LOGI(TAG, "Stop requested during abort, entering IDLE");
        g_scan_server.abort_flag = false;
        g_scan_server.stop_flag = false;
        g_scan_server.state = SCAN_STATE_IDLE;
        pdk_msg_pub(PDK_MSG_SCAN_COMPLETED, NULL, 0);
        return;
    }

    g_scan_server.abort_flag = false;
    g_scan_server.state = SCAN_STATE_SCANNING;
    xSemaphoreGive(g_scan_server.state_sem);
}

static void handle_state_scanning(void)
{
    int ret;
    bool was_capturing = scan_cv_is_capturing();

    if (!was_capturing && (g_scan_server.stop_flag || g_scan_server.abort_flag)) {
        LISA_LOGI(TAG, "Scan stopped before OCR start");
        g_scan_server.state = SCAN_STATE_DONE;
        xSemaphoreGive(g_scan_server.state_sem);
        return;
    }

    /* Ensure camera capture is started (idempotent - safe to call multiple times) */
    ret = scan_cv_start_capture();
    if (ret != 0) {
        LISA_LOGE(TAG, "scan_cv_start_capture failed: %d", ret);
        g_scan_server.error = SCAN_ERR_OCR_FAILED;
        g_scan_server.state = SCAN_STATE_ERROR;
        xSemaphoreGive(g_scan_server.state_sem);
        return;
    }

    if (!was_capturing) {
        pdk_msg_pub(PDK_MSG_SCAN_OCR_START, NULL, 0);
    }

    /* Check for stop or abort */
    if (g_scan_server.stop_flag) {
        LISA_LOGI(TAG, "Stop requested, ending capture");
        ret = scan_cv_stop_capture(30000);
        if (ret != 0) {
            LISA_LOGE(TAG, "scan_cv_stop_capture failed: %d", ret);
            g_scan_server.error = SCAN_ERR_OCR_FAILED;
            g_scan_server.state = SCAN_STATE_ERROR;
            xSemaphoreGive(g_scan_server.state_sem);
            return;
        }
        g_scan_server.state = SCAN_STATE_OCR_DONE;
        xSemaphoreGive(g_scan_server.state_sem);
        return;
    }

    if (g_scan_server.abort_flag) {
        LISA_LOGI(TAG, "Abort requested during capturing");
        scan_cv_stop_capture(100); /* Quick cleanup */
        g_scan_server.state = SCAN_STATE_DONE;
        xSemaphoreGive(g_scan_server.state_sem);
        return;
    }

    /* Capture one frame */
    ret = scan_cv_capture_one_frame();
    if (ret < 0) {
        LISA_LOGE(TAG, "scan_cv_capture_one_frame failed: %d", ret);
        g_scan_server.error = SCAN_ERR_OCR_FAILED;
        g_scan_server.state = SCAN_STATE_ERROR;
        xSemaphoreGive(g_scan_server.state_sem);
        return;
    }

    /* Continue capturing - give semaphore to process next frame */
    xSemaphoreGive(g_scan_server.state_sem);
}

static void handle_state_ocr_done(void)
{
    /* When a cutline callback is registered, scan_cv has already delivered
     * the cutline images. Skip OCR/TTS/translation and finish the scan. */
    if (g_scan_server.cutline_cb != NULL) {
        LISA_LOGI(TAG, "Cutline callback active: skipping OCR/TTS/translation");
        scan_cv_cleanup();
        g_scan_server.state = SCAN_STATE_DONE;
        return;
    }

    LISA_LOGI(TAG, "OCR completed, retrieving result");

    const char *ocr_text = scan_cv_get_ocr_result();
    if (!ocr_text || strlen(ocr_text) == 0) {
        LISA_LOGE(TAG, "OCR result is empty");
        g_scan_server.error = SCAN_ERR_OCR_FAILED;
        g_scan_server.state = SCAN_STATE_ERROR;
        return;
    }

    struct app_datas *datas = get_app_datas();
    if (!datas) {
        g_scan_server.error = SCAN_ERR_OCR_FAILED;
        g_scan_server.state = SCAN_STATE_ERROR;
        return;
    }

    bool is_multiline = (g_scan_server.tool_scan_mode_value == SCAN_CALIB_MODE_MULTILINE);

    if (is_multiline) {
        if (g_scan_server.multiline_clear_before_append) {
            datas->scan_ocr_text[0] = '\0';
            g_scan_server.multiline_clear_before_append = false;
        }

        /* 多行模式：追加拼接到 scan_ocr_text */
        size_t cur_len = strlen(datas->scan_ocr_text);
        size_t new_len = strlen(ocr_text);
        size_t buf_size = sizeof(datas->scan_ocr_text);

        if (cur_len + new_len < buf_size) {
            memcpy(datas->scan_ocr_text + cur_len, ocr_text, new_len);
            datas->scan_ocr_text[cur_len + new_len] = '\0';
        } else {
            /* 缓冲区不够，截断 */
            size_t copy_len = buf_size - 1 - cur_len;
            if (copy_len > 0) {
                memcpy(datas->scan_ocr_text + cur_len, ocr_text, copy_len);
            }
            datas->scan_ocr_text[buf_size - 1] = '\0';
            LISA_LOGW(TAG, "multiline buffer full, text truncated");
        }
        LISA_LOGI(TAG, "Multiline OCR text (appended): %s", datas->scan_ocr_text);
    } else {
        /* 单行模式：直接覆盖 */
        strncpy(datas->scan_ocr_text, ocr_text, sizeof(datas->scan_ocr_text) - 1);
        datas->scan_ocr_text[sizeof(datas->scan_ocr_text) - 1] = '\0';
        LISA_LOGI(TAG, "OCR text: %s", ocr_text);
    }

    /* Cleanup CV resources */
    scan_cv_cleanup();

    if (g_scan_server.abort_flag) {
        LISA_LOGI(TAG, "Scan aborted after OCR");
        g_scan_server.state = SCAN_STATE_DONE;
        return;
    }

    /* Detect language */
    language_type_e lang_type = language_detect(datas->scan_ocr_text, LANGUAGE_DETECT_FIX_PRIORITY);
    datas->scan_language = (lang_type == LANGUAGE_TYPE_CN) ? 0 : 1;
    LISA_LOGI(TAG, "Detected language: %s", (datas->scan_language == 0) ? "Chinese" : "English");

    if (is_multiline) {
        /* 多行模式：进入等待状态 */
        g_scan_server.state = SCAN_STATE_MULTILINE_WAITING;
    } else {
        /* 单行模式：发送 OCR 结果，直接进入 TTS */
        pdk_msg_pub(PDK_MSG_SCAN_OCR_RESULT, (void *)datas->scan_ocr_text,
                    strlen(datas->scan_ocr_text) + 1);
        g_scan_server.state = SCAN_STATE_TTS_ORIGINAL;
    }
}

static void handle_state_multiline_waiting(void)
{
    LISA_LOGI(TAG, "Multiline waiting (timeout=%u ms)", g_scan_server.multiline_timeout_ms);

    /* 带超时等待：on_scan_start 会给 state_sem 并设置 state=SCANNING */
    BaseType_t ret = xSemaphoreTake(g_scan_server.state_sem,
                                     pdMS_TO_TICKS(g_scan_server.multiline_timeout_ms));

    if (ret == pdPASS) {
        /* 被唤醒：检查是新扫描还是 abort */
        if (g_scan_server.abort_flag) {
            LISA_LOGI(TAG, "Multiline waiting aborted");
            g_scan_server.state = SCAN_STATE_DONE;
            xSemaphoreGive(g_scan_server.state_sem);
            return;
        }

        /* on_scan_start 已设置 state=SCANNING 并亮灯，直接返回让状态机处理 */
        LISA_LOGI(TAG, "New scan line started, continuing multiline");
        xSemaphoreGive(g_scan_server.state_sem);
        return;
    }

    /* 超时：将拼接后的完整文本送入后续流程 */
    LISA_LOGI(TAG, "Multiline timeout, proceeding with full text");

    struct app_datas *datas = get_app_datas();
    if (datas && datas->scan_ocr_text[0]) {
        /* Detect language */
        language_type_e lang_type = language_detect(datas->scan_ocr_text, LANGUAGE_DETECT_FIX_PRIORITY);
        datas->scan_language = (lang_type == LANGUAGE_TYPE_CN) ? 0 : 1;
        LISA_LOGI(TAG, "Detected language: %s", (datas->scan_language == 0) ? "Chinese" : "English");

        pdk_msg_pub(PDK_MSG_SCAN_OCR_RESULT, (void *)datas->scan_ocr_text,
                    strlen(datas->scan_ocr_text) + 1);
    }

    g_scan_server.state = SCAN_STATE_TTS_ORIGINAL;
    xSemaphoreGive(g_scan_server.state_sem);
}

static void handle_state_tts_original(void)
{
    LISA_LOGI(TAG, "Starting TTS for original text");

    int ret = scan_xtts_init();
    if (ret != 0) {
        LISA_LOGE(TAG, "XTTS init failed: %d", ret);
        g_scan_server.error = SCAN_ERR_XTTS_INIT_FAILED;
        g_scan_server.state = SCAN_STATE_ERROR;
        return;
    }

    if (g_scan_server.abort_flag) {
        LISA_LOGI(TAG, "Scan interrupted during XTTS init, entering new scan");
        scan_xtts_cleanup();
        abort_enter_new_scan();
        return;
    }

    struct app_datas *datas = get_app_datas();
    const char *ocr_text = (datas && datas->scan_ocr_text[0]) ? datas->scan_ocr_text : NULL;
    if (!ocr_text) {
        LISA_LOGE(TAG, "OCR text not found in app_datas");
        scan_xtts_cleanup();
        g_scan_server.error = SCAN_ERR_TTS_FAILED;
        g_scan_server.state = SCAN_STATE_ERROR;
        return;
    }

    /* Publish TTS original start message */
    pdk_msg_pub(PDK_MSG_SCAN_TTS_ORIGINAL_START, NULL, 0);

    ret = scan_xtts_synthesize(ocr_text, datas->scan_language);
    if (ret != 0) {
        LISA_LOGE(TAG, "TTS synthesis failed: %d", ret);
        scan_xtts_cleanup();
        g_scan_server.error = SCAN_ERR_TTS_FAILED;
        g_scan_server.state = SCAN_STATE_ERROR;
        return;
    }

    if (g_scan_server.abort_flag) {
        LISA_LOGI(TAG, "Scan interrupted during TTS original, entering new scan");
        scan_xtts_cleanup();
        abort_enter_new_scan();
        return;
    }

    g_scan_server.state = SCAN_STATE_TTS_ORIGINAL_PLAYING;
}

static void handle_state_tts_original_playing(void)
{
    LISA_LOGI(TAG, "TTS original playback completed");

    scan_xtts_cleanup();

    /* Publish TTS original done message */
    pdk_msg_pub(PDK_MSG_SCAN_TTS_ORIGINAL_DONE, NULL, 0);

    if (g_scan_server.abort_flag) {
        LISA_LOGI(TAG, "Scan interrupted after TTS original, entering new scan");
        abort_enter_new_scan();
        return;
    }

    g_scan_server.state = SCAN_STATE_TRANSLATING;
}

static void handle_state_translating(void)
{
    LISA_LOGI(TAG, "Starting translation");

    int ret = scan_translation_init();
    if (ret != 0) {
        LISA_LOGE(TAG, "Translation init failed: %d", ret);
        g_scan_server.error = SCAN_ERR_TRANSLATION_INIT_FAILED;
        g_scan_server.state = SCAN_STATE_ERROR;
        return;
    }

    struct app_datas *datas = get_app_datas();
    const char *ocr_text = (datas && datas->scan_ocr_text[0]) ? datas->scan_ocr_text : NULL;
    if (!ocr_text) {
        LISA_LOGE(TAG, "OCR text not found in app_datas");
        scan_translation_cleanup();
        g_scan_server.error = SCAN_ERR_TRANSLATION_FAILED;
        g_scan_server.state = SCAN_STATE_ERROR;
        return;
    }

    ret = scan_translation_translate(ocr_text, datas->scan_language);
    if (ret != 0) {
        LISA_LOGE(TAG, "Translation failed: %d", ret);
        scan_translation_cleanup();
        g_scan_server.error = SCAN_ERR_TRANSLATION_FAILED;
        g_scan_server.state = SCAN_STATE_ERROR;
        return;
    }

    if (g_scan_server.abort_flag) {
        LISA_LOGI(TAG, "Scan interrupted during translation, entering new scan");
        scan_translation_cleanup();
        abort_enter_new_scan();
        return;
    }

    g_scan_server.state = SCAN_STATE_TRANSLATION_DONE;
}

static void handle_state_translation_done(void)
{
    LISA_LOGI(TAG, "Translation completed, retrieving result");

    const char *translated_text = scan_translation_get_result();
    if (!translated_text || strlen(translated_text) == 0) {
        LISA_LOGE(TAG, "Translation result is empty");
        scan_translation_cleanup();
        g_scan_server.error = SCAN_ERR_TRANSLATION_FAILED;
        g_scan_server.state = SCAN_STATE_ERROR;
        return;
    }

    /* Store translation result to app_datas */
    struct app_datas *datas = get_app_datas();
    if (datas) {
        strncpy(datas->scan_translation_text, translated_text,
                sizeof(datas->scan_translation_text) - 1);
        datas->scan_translation_text[sizeof(datas->scan_translation_text) - 1] = '\0';
    }
    LISA_LOGI(TAG, "Translated text: %s", translated_text);

    /* Publish translation result message */
    pdk_msg_pub(PDK_MSG_SCAN_TRANSLATION_RESULT, (void *)translated_text,
                strlen(translated_text) + 1);

    /* Cleanup translation resources */
    scan_translation_cleanup();

    if (g_scan_server.abort_flag) {
        LISA_LOGI(TAG, "Scan interrupted after translation, entering new scan");
        abort_enter_new_scan();
        return;
    }

    g_scan_server.state = SCAN_STATE_TTS_TRANSLATED;
}

static void handle_state_tts_translated(void)
{
    LISA_LOGI(TAG, "Starting TTS for translated text");

    int ret = scan_xtts_init();
    if (ret != 0) {
        LISA_LOGE(TAG, "XTTS init failed: %d", ret);
        g_scan_server.error = SCAN_ERR_XTTS_INIT_FAILED;
        g_scan_server.state = SCAN_STATE_ERROR;
        return;
    }

    if (g_scan_server.abort_flag) {
        LISA_LOGI(TAG, "Scan interrupted during XTTS init (translated), entering new scan");
        scan_xtts_cleanup();
        abort_enter_new_scan();
        return;
    }

    struct app_datas *datas = get_app_datas();
    const char *translated_text = (datas && datas->scan_translation_text[0]) ?
                                   datas->scan_translation_text : NULL;
    if (!translated_text) {
        LISA_LOGE(TAG, "Translated text not found in app_datas");
        scan_xtts_cleanup();
        g_scan_server.error = SCAN_ERR_TTS_FAILED;
        g_scan_server.state = SCAN_STATE_ERROR;
        return;
    }

    /* Publish TTS translated start message */
    pdk_msg_pub(PDK_MSG_SCAN_TTS_TRANSLATED_START, NULL, 0);

    /* Use target language for translated text (opposite of source) */
    uint8_t target_language = (datas->scan_language == 0) ? 1 : 0;
    ret = scan_xtts_synthesize(translated_text, target_language);
    if (ret != 0) {
        LISA_LOGE(TAG, "TTS synthesis failed: %d", ret);
        scan_xtts_cleanup();
        g_scan_server.error = SCAN_ERR_TTS_FAILED;
        g_scan_server.state = SCAN_STATE_ERROR;
        return;
    }

    if (g_scan_server.abort_flag) {
        LISA_LOGI(TAG, "Scan interrupted during TTS translated, entering new scan");
        scan_xtts_cleanup();
        abort_enter_new_scan();
        return;
    }

    g_scan_server.state = SCAN_STATE_TTS_TRANSLATED_PLAYING;
}

static void handle_state_tts_translated_playing(void)
{
    LISA_LOGI(TAG, "TTS translated playback completed");

    scan_xtts_cleanup();

    /* Publish TTS translated done message */
    pdk_msg_pub(PDK_MSG_SCAN_TTS_TRANSLATED_DONE, NULL, 0);

    if (g_scan_server.abort_flag) {
        LISA_LOGI(TAG, "Scan interrupted after TTS translated, entering new scan");
        abort_enter_new_scan();
        return;
    }

    g_scan_server.state = SCAN_STATE_DONE;
}

static void handle_state_done(void)
{
    LISA_LOGI(TAG, "Scan workflow completed");

    /* Publish completed message */
    pdk_msg_pub(PDK_MSG_SCAN_COMPLETED, NULL, 0);

    g_scan_server.abort_flag = false;
    g_scan_server.stop_flag = false;
    g_scan_server.multiline_clear_before_append = false;
    g_scan_server.error = SCAN_ERR_NONE;

    if (g_scan_server.pending_enter_calibration) {
        scan_server_enter_calibration_mode();
        if (g_scan_server.calib_state == SCAN_CALIB_ERROR) {
            xSemaphoreGive(g_scan_server.state_sem);
        }
        return;
    }

    g_scan_server.state = SCAN_STATE_IDLE;
}

static void handle_calib_streaming(void)
{
    int ret = scan_calib_start_streaming();
    if (ret != 0) {
        LISA_LOGE(TAG, "scan_calib_start_streaming failed: %d", ret);
        g_scan_server.error = SCAN_ERR_CALIB_FAILED;
        g_scan_server.calib_state = SCAN_CALIB_ERROR;
        xSemaphoreGive(g_scan_server.state_sem);
        return;
    }

    ret = scan_calib_stream_once();
    if (ret != 0) {
        LISA_LOGE(TAG, "scan_calib_stream_once failed: %d", ret);
        scan_calib_stop_streaming();
        g_scan_server.error = SCAN_ERR_CALIB_FAILED;
        g_scan_server.calib_state = SCAN_CALIB_ERROR;
        xSemaphoreGive(g_scan_server.state_sem);
        return;
    }

    if (g_scan_server.runtime_mode == SCAN_RUNTIME_CALIBRATION &&
        g_scan_server.calib_state == SCAN_CALIB_STREAMING) {
        vTaskDelay(pdMS_TO_TICKS(100));
        xSemaphoreGive(g_scan_server.state_sem);
    }
}

static void handle_calib_error(void)
{
    scan_calib_stop_streaming();
    g_scan_server.calib_state = SCAN_CALIB_IDLE;
    g_scan_server.error = SCAN_ERR_NONE;
}

/* ============================================================================
 * Section 5: State Machine Task
 * ============================================================================ */

static void scan_server_task(void *param)
{
    (void)param;

    LISA_LOGI(TAG, "Scan server task started");

    while (1) {
        /* Wait for state change */
        xSemaphoreTake(g_scan_server.state_sem, portMAX_DELAY);

        if (g_scan_server.runtime_mode == SCAN_RUNTIME_CALIBRATION) {
            switch (g_scan_server.calib_state) {
            case SCAN_CALIB_IDLE:
                break;

            case SCAN_CALIB_STREAMING:
                handle_calib_streaming();
                break;

            case SCAN_CALIB_ERROR:
                handle_calib_error();
                break;

            default:
                LISA_LOGE(TAG, "Unknown calibration state: %d", g_scan_server.calib_state);
                g_scan_server.calib_state = SCAN_CALIB_IDLE;
                break;
            }
            continue;
        }

        /* Process current state */
        switch (g_scan_server.state) {
        case SCAN_STATE_IDLE:
            if (g_scan_server.pending_enter_calibration) {
                scan_server_enter_calibration_mode();
                if (g_scan_server.calib_state == SCAN_CALIB_ERROR) {
                    xSemaphoreGive(g_scan_server.state_sem);
                }
            }
            break;

        case SCAN_STATE_SCANNING:
            handle_state_scanning();
            /* Note: handle_state_scanning gives semaphore itself */
            break;

        case SCAN_STATE_OCR_DONE:
            handle_state_ocr_done();
            xSemaphoreGive(g_scan_server.state_sem);
            break;

        case SCAN_STATE_MULTILINE_WAITING:
            handle_state_multiline_waiting();
            /* Note: handle_state_multiline_waiting gives semaphore itself */
            break;

        case SCAN_STATE_TTS_ORIGINAL:
            handle_state_tts_original();
            xSemaphoreGive(g_scan_server.state_sem);
            break;

        case SCAN_STATE_TTS_ORIGINAL_PLAYING:
            handle_state_tts_original_playing();
            xSemaphoreGive(g_scan_server.state_sem);
            break;

        case SCAN_STATE_TRANSLATING:
            handle_state_translating();
            xSemaphoreGive(g_scan_server.state_sem);
            break;

        case SCAN_STATE_TRANSLATION_DONE:
            handle_state_translation_done();
            xSemaphoreGive(g_scan_server.state_sem);
            break;

        case SCAN_STATE_TTS_TRANSLATED:
            handle_state_tts_translated();
            xSemaphoreGive(g_scan_server.state_sem);
            break;

        case SCAN_STATE_TTS_TRANSLATED_PLAYING:
            handle_state_tts_translated_playing();
            xSemaphoreGive(g_scan_server.state_sem);
            break;

        case SCAN_STATE_DONE:
            handle_state_done();
            break;

        case SCAN_STATE_ERROR:
            if (scan_cv_is_capturing()) {
                scan_cv_stop_capture(100);
            }
            LISA_LOGE(TAG, "Scan error: %d", g_scan_server.error);
            pdk_msg_pub(PDK_MSG_SCAN_ERROR, &g_scan_server.error,
                        sizeof(g_scan_server.error));
            g_scan_server.abort_flag = false;
            g_scan_server.stop_flag = false;
            g_scan_server.multiline_clear_before_append = false;
            g_scan_server.error = SCAN_ERR_NONE;
            if (g_scan_server.pending_enter_calibration) {
                scan_server_enter_calibration_mode();
                if (g_scan_server.calib_state == SCAN_CALIB_ERROR) {
                    xSemaphoreGive(g_scan_server.state_sem);
                }
            } else {
                g_scan_server.state = SCAN_STATE_IDLE;
            }
            break;

        default:
            LISA_LOGE(TAG, "Unknown state: %d", g_scan_server.state);
            g_scan_server.state = SCAN_STATE_IDLE;
            break;
        }
    }
}

/* ============================================================================
 * Section 6: Public API
 * ============================================================================ */

int scan_server_init(void)
{
    LISA_LOGI(TAG, "Initializing scan server");

#ifdef CONFIG_ACOMP_RESMGR

    int res_ret = resmgr_init(CONFIG_ACOMP_RESMGR_FLASH_ADDR);
    if (res_ret != 0) {
        LISA_LOGW(TAG, "resmgr_init failed: %d", res_ret);
    }
#endif

    /* Initialize semaphore */
    g_scan_server.state_sem = xSemaphoreCreateBinary();
    if (!g_scan_server.state_sem) {
        LISA_LOGE(TAG, "Failed to create state semaphore");
        return -1;
    }

    int light_ret = scan_light_init();
    if (light_ret != 0) {
        LISA_LOGE(TAG, "Failed to initialize scan light: %d", light_ret);
        return light_ret;
    }

    /* Subscribe to messages */
    pdk_msg_sub(PDK_MSG_SCAN_START, on_scan_start, NULL);
    pdk_msg_sub(PDK_MSG_SCAN_STOP, on_scan_stop, NULL);
    pdk_msg_sub(PDK_MSG_SCAN_ABORT, on_scan_abort, NULL);

    /* Initialize CV module for normal scan workflow */
    int cv_ret = scan_cv_init();
    if (cv_ret != 0) {
        LISA_LOGE(TAG, "Failed to initialize CV module: %d", cv_ret);
        return cv_ret;
    }

    if (scan_calib_init() != 0) {
        LISA_LOGE(TAG, "Failed to initialize scan calibration module");
        return -1;
    }

    scan_calib_load_params();

    app_usb_cdc_register_raw_cmd_handler(scan_server_handle_calib_usb_cmd);

    /* Create state machine task */
    BaseType_t ret = xTaskCreate(
        scan_server_task,
        "scan_server",
        SCAN_SERVER_STACK_SIZE / sizeof(StackType_t),
        NULL,
        SCAN_SERVER_PRIORITY,
        &g_scan_server.task_handle
    );

    if (ret != pdPASS) {
        LISA_LOGE(TAG, "Failed to create scan server task");
        vSemaphoreDelete(g_scan_server.state_sem);
        return -1;
    }

    lisa_device_t *gpio_dev = lisa_device_get(SCAN_KEY_DEVICE_NAME);
    int level = lisa_gpio_read_pin(gpio_dev, SCAN_KEY_PIN);
    bool boot_auto_scan = scanpen_power_boot_should_auto_scan();
    LISA_LOGI(TAG, "auto scan check: boot_auto_scan=%d, scan_key_level=%d", boot_auto_scan, level);
    if (boot_auto_scan && (level == 0)) {
        LISA_LOGI(TAG, "auto scan start published");
        pdk_msg_pub(PDK_MSG_SCAN_START, NULL, 0);
    }
    LISA_LOGI(TAG, "Scan server initialized successfully");
    return 0;
}
SYS_INIT(scan_server_init, SYS_INIT_LEVEL_PRE_APPLICATION, 45);

void scan_server_set_multiline_timeout(uint32_t timeout_ms)
{
    g_scan_server.multiline_timeout_ms = timeout_ms;
    LISA_LOGI(TAG, "multiline timeout set to %u ms", timeout_ms);
}

void scan_server_set_cutline_cb(scan_cutline_image_cb_t cb, void *user_data)
{
    g_scan_server.cutline_cb = cb;
    g_scan_server.cutline_cb_user_data = user_data;
    scan_cv_set_cutline_cb(cb, user_data);

    LISA_LOGI(TAG, "cutline callback %s", cb != NULL ? "enabled" : "disabled");
}
