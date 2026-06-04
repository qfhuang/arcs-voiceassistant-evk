#include "wakeup_service.h"
#include "wakeup_audio_in.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "FreeRTOS.h"
#include "semphr.h"
#include "task.h"

#define TAG "wakeup_srv"

#include "acomp_wakeup.h"
#include "cJSON.h"
#include "lisa_log.h"
#include "sysheap.h"

#define WAKEUP_AUDIO_IN_STREAM_CH_INDEX 0
#define WAKEUP_AUDIO_IN_STREAM_CH_NAME "stream.mix2ch"
#define WAKEUP_AUDIO_IN_STREAM_BUF_SIZE (sizeof(acomp_wakeup_audio_in_t) * ACOMP_WAKEUP_AUDIO_INPUT_SAMPLE_CNT)
#define WAKEUP_AUDIO_IN_STREAM_NUM_DESCS 4
#define WAKEUP_AUDIO_IN_STREAM_KICK_AUTO 1

/* R2M audio output stream (降噪后音频) */
#define WAKEUP_SERVICE_OUT_STREAM_CH_INDEX 1
#define WAKEUP_SERVICE_OUT_STREAM_CH_NAME "stream.tocloud"
#define WAKEUP_SERVICE_OUT_STREAM_BUF_SIZE 15360
#define WAKEUP_SERVICE_OUT_STREAM_NUM_DESCS 8
#define WAKEUP_SERVICE_OUT_STREAM_KICK_AUTO 1

/* Audio output stream frame parameters */
#define WAKEUP_SERVICE_OUT_REC_FRM_SAMPS 256
#define WAKEUP_SERVICE_OUT_REC_CHANNELS 5
#define WAKEUP_SERVICE_OUT_ONE_CHANNEL_SIZE (WAKEUP_SERVICE_OUT_REC_FRM_SAMPS * sizeof(short))

#if defined(CONFIG_ACOMP_WAKEUP_ALGORITHM_TYPE_DUAL_MIC) || defined(CONFIG_SINGLE_WAKEUP_SERVICE_AUDIO_IN_TYPE_DUAL_MIC)
typedef struct {
    short mic0;
    short mic1;
} wakeup_service_mic_in_t;
#elif defined(CONFIG_ACOMP_WAKEUP_ALGORITHM_TYPE_SINGLE_MIC) && defined(CONFIG_SINGLE_WAKEUP_SERVICE_AUDIO_IN_TYPE_SINGLE_MIC)
typedef struct {
    short mic0;
} wakeup_service_mic_in_t;
#endif

typedef struct {
    short ref0;
} wakeup_service_ref_in_t;

typedef struct {
    bool initialized;
    bool acomp_ready;
    bool in_stream_enabled;
    bool out_stream_enabled;
    bool out_task_running;
    uint32_t generation;
    algo_state_t state;
    wakeup_service_config_t config;
    wakeup_service_resources_t resources;
    wakeup_service_sensitivity_level_t sensitivity_level;
    bool sensitivity_configured;
    bool fan_on;
    bool fan_state_configured;
    SemaphoreHandle_t rx_sem;
    TaskHandle_t out_task_handle;
    struct wakeup_service_result_node *result_cb_head;
    struct wakeup_service_audio_out_node *audio_out_cb_head;
    struct wakeup_service_raw_stream_node *raw_stream_cb_head;
} wakeup_service_state_t;

static wakeup_service_state_t g_wakeup_state = {0};

static void wakeup_service_set_config(const wakeup_service_config_t *config)
{
    g_wakeup_state.config = *config;
    if (config->resources != NULL) {
        g_wakeup_state.resources = *config->resources;
        g_wakeup_state.config.resources = &g_wakeup_state.resources;
    }
}

static void wakeup_service_map_resources(acomp_wakeup_resource_config_t *dst,
                                         const wakeup_service_resources_t *src)
{
    if (dst == NULL || src == NULL) {
        return;
    }

    dst->mlp.storage = (acomp_wakeup_res_storage_t)src->mlp.storage;
    dst->mlp.addr = src->mlp.addr;
    dst->mlp.size = src->mlp.size;
    dst->wrap.storage = (acomp_wakeup_res_storage_t)src->wrap.storage;
    dst->wrap.addr = src->wrap.addr;
    dst->wrap.size = src->wrap.size;
}

static bool wakeup_service_resource_item_valid(const wakeup_service_res_item_t *item)
{
    if (item == NULL || item->size == 0U) {
        return false;
    }

    /* For SD/eMMC resources, addr carries the disk offset so 0 is valid. */
    if (item->storage == WAKEUP_SERVICE_RES_STORAGE_SD) {
        return true;
    }

    return item->addr != 0U;
}

static bool wakeup_service_has_custom_resources(void)
{
    const wakeup_service_resources_t *resources = g_wakeup_state.config.resources;

    return resources != NULL && wakeup_service_resource_item_valid(&resources->mlp) &&
           wakeup_service_resource_item_valid(&resources->wrap);
}

static void wakeup_service_event_handler(uint32_t event, void *event_data, uint32_t event_data_len, void *priv);

static void wakeup_service_audio_in_frame_cb(const wakeup_audio_in_frame_t *frame, void *user_data)
{
    const wakeup_service_mic_in_t *mic;
    const wakeup_service_ref_in_t *ref;
    uint8_t *buffer;
    uint32_t buf_size;
    uint16_t desc_idx;
    uint32_t frames;
    uint32_t max_frames;
    acomp_wakeup_audio_in_t *dst;

    (void)user_data;

    if (frame == NULL || frame->mic_data == NULL || frame->sample_cnt == 0 ||
        !algo_state_is_running(g_wakeup_state.state) || !g_wakeup_state.in_stream_enabled) {
        return;
    }

    buffer = acomp_wakeup_stream_tx_buffer_alloc(WAKEUP_AUDIO_IN_STREAM_CH_INDEX, &buf_size, &desc_idx);
    if (buffer == NULL || buf_size == 0) {
        LOGE("acomp_wakeup_stream_tx_buffer_alloc failed");
        return;
    }

    mic = (const wakeup_service_mic_in_t *)frame->mic_data;
    ref = (const wakeup_service_ref_in_t *)frame->ref_data;
    frames = frame->sample_cnt;
    max_frames = buf_size / sizeof(acomp_wakeup_audio_in_t);
    if (frames > max_frames) {
        frames = max_frames;
    }

    dst = (acomp_wakeup_audio_in_t *)buffer;
    for (uint32_t i = 0; i < frames; i++) {
#if defined(CONFIG_ACOMP_WAKEUP_ALGORITHM_TYPE_DUAL_MIC)
        dst[i].mic0 = mic[i].mic0;
        dst[i].mic1 = mic[i].mic1;
        dst[i].ref0 = (ref != NULL) ? ref[i].ref0 : 0;
        dst[i].ref1 = (ref != NULL) ? ref[i].ref0 : 0;
#elif defined(CONFIG_SINGLE_WAKEUP_SERVICE_AUDIO_IN_TYPE_SINGLE_MIC)
        dst[i].mic0 = mic[i].mic0;
        dst[i].ref0 = (ref != NULL) ? ref[i].ref0 : 0;
#else
        dst[i].mic0 = mic[i].mic0;
        dst[i].ref0 = mic[i].mic1;
#endif
    }

    acomp_wakeup_stream_tx_buffer_submit(WAKEUP_AUDIO_IN_STREAM_CH_INDEX,
                                         buffer,
                                         frames * sizeof(acomp_wakeup_audio_in_t),
                                         desc_idx);
}

static void wakeup_service_dispatch(const wakeup_service_result_t *result)
{
    struct wakeup_service_result_node *n;

    for (n = g_wakeup_state.result_cb_head; n != NULL; n = n->next) {
        n->cb(result, n->user_data);
    }
}

static void wakeup_service_copy_text(char *dst, size_t dst_size, const char *src)
{
    if (dst == NULL || dst_size == 0) {
        return;
    }

    if (src == NULL) {
        dst[0] = '\0';
        return;
    }

    strncpy(dst, src, dst_size - 1);
    dst[dst_size - 1] = '\0';
}

static void wakeup_service_parse_result_json(const char *raw_text, wakeup_service_result_t *result)
{
    cJSON *root;
    cJSON *result_list;
    cJSON *result_item;
    cJSON *keyword_item;
    cJSON *intent_item;
    cJSON *resource_item;
    cJSON *ncm_item;
    cJSON *main_item;

    if (raw_text == NULL || result == NULL) {
        return;
    }

    root = cJSON_Parse(raw_text);
    if (root == NULL) {
        LOGW("Failed to parse wakeup result JSON");
        return;
    }

    result_list = cJSON_GetObjectItem(root, "rlt");
    if (!cJSON_IsArray(result_list) || cJSON_GetArraySize(result_list) <= 0) {
        cJSON_Delete(root);
        return;
    }

    result_item = cJSON_GetArrayItem(result_list, 0);
    if (result_item == NULL) {
        cJSON_Delete(root);
        return;
    }

    keyword_item = cJSON_GetObjectItem(result_item, "keyword");
    intent_item = cJSON_GetObjectItem(result_item, "intent");
    if (!cJSON_IsString(intent_item)) {
        intent_item = cJSON_GetObjectItem(result_item, "intentStr");
    }
    resource_item = cJSON_GetObjectItem(result_item, "iresid");
    ncm_item = cJSON_GetObjectItem(result_item, "ncm");
    main_item = cJSON_GetObjectItem(result_item, "bMain");

    if (cJSON_IsString(keyword_item)) {
        wakeup_service_copy_text(result->keyword, sizeof(result->keyword), keyword_item->valuestring);
    }

    if (cJSON_IsString(intent_item)) {
        wakeup_service_copy_text(result->intent, sizeof(result->intent), intent_item->valuestring);
    }

    if (cJSON_IsNumber(resource_item)) {
        result->resource_id = (uint16_t)resource_item->valueint;
    }

    if (cJSON_IsNumber(ncm_item)) {
        result->ncm = (uint16_t)ncm_item->valueint;
    }

    if (cJSON_IsNumber(main_item)) {
        result->main_keyword = main_item->valueint;
    } else {
        result->main_keyword = -1;
    }

    cJSON_Delete(root);
}

static int wakeup_service_ensure_acomp_ready(void)
{
    int ret;

    if (g_wakeup_state.acomp_ready) {
        return 0;
    }

    ret = acomp_wakeup_init();
    if (ret != ACOMP_ERR_OK) {
        LOGE("acomp_wakeup_init failed: %d", ret);
        return ret;
    }

    ret = acomp_wakeup_add_callback(WAKEUP_CB_EVENT_ENGINE_RLT | WAKEUP_CB_EVENT_ENGINE_TIMEOUT |
                                        WAKEUP_CB_EVENT_ENGINE_ANGLE | WAKEUP_CB_EVENT_STREAM_UPDATE |
                                        WAKEUP_CB_EVENT_ENGINE_SWITCH_MODE,
                                    wakeup_service_event_handler,
                                    NULL);
    if (ret != ACOMP_ERR_OK) {
        LOGE("acomp_wakeup_add_callback failed: %d", ret);
        acomp_wakeup_deinit();
        return ret;
    }
    g_wakeup_state.acomp_ready = true;
    return 0;
}

static int wakeup_service_prepare_runtime(void)
{
    int ret;
    acomp_stream_chn_create_desc_t in_desc = {
        .cname = WAKEUP_AUDIO_IN_STREAM_CH_NAME,
        .direction = ACOMP_STREAM_DIRECTION_M2R,
        .index = WAKEUP_AUDIO_IN_STREAM_CH_INDEX,
        .buffer_size = WAKEUP_AUDIO_IN_STREAM_BUF_SIZE,
        .num_descs = WAKEUP_AUDIO_IN_STREAM_NUM_DESCS,
        .kick_policy = WAKEUP_AUDIO_IN_STREAM_KICK_AUTO,
    };

    ret = wakeup_service_ensure_acomp_ready();
    if (ret != 0) {
        return ret;
    }

    if (!g_wakeup_state.in_stream_enabled) {
        ret = acomp_wakeup_stream_ch_enable(WAKEUP_AUDIO_IN_STREAM_CH_INDEX, &in_desc);
        if (ret != ACOMP_ERR_OK) {
            LOGE("acomp_wakeup_stream_ch_enable(in) failed: %d", ret);
            return ret;
        }
        g_wakeup_state.in_stream_enabled = true;
    }

    /* R2M output stream (降噪后音频) */
    if (!g_wakeup_state.out_stream_enabled) {
        acomp_stream_chn_create_desc_t rx_desc = {
            .cname = WAKEUP_SERVICE_OUT_STREAM_CH_NAME,
            .direction = ACOMP_STREAM_DIRECTION_R2M,
            .index = WAKEUP_SERVICE_OUT_STREAM_CH_INDEX,
            .buffer_size = WAKEUP_SERVICE_OUT_STREAM_BUF_SIZE,
            .num_descs = WAKEUP_SERVICE_OUT_STREAM_NUM_DESCS,
            .kick_policy = WAKEUP_SERVICE_OUT_STREAM_KICK_AUTO,
        };

        if (g_wakeup_state.rx_sem == NULL) {
            g_wakeup_state.rx_sem = xSemaphoreCreateBinary();
            if (g_wakeup_state.rx_sem == NULL) {
                LOGE("Failed to create rx semaphore");
                return -1;
            }
        }

        ret = acomp_wakeup_stream_ch_enable(WAKEUP_SERVICE_OUT_STREAM_CH_INDEX, &rx_desc);
        if (ret != ACOMP_ERR_OK) {
            LOGE("acomp_wakeup_stream_ch_enable(out) failed: %d", ret);
            return ret;
        }
        g_wakeup_state.out_stream_enabled = true;
    }

    return 0;
}

static int wakeup_service_prepare_remote(void)
{
    acomp_wakeup_resource_config_t acomp_resources = {0};

    if (!wakeup_service_has_custom_resources()) {
        return acomp_wakeup_prepare();
    }

    wakeup_service_map_resources(&acomp_resources, g_wakeup_state.config.resources);
    return acomp_wakeup_prepare_with_resources(&acomp_resources);
}

static void wakeup_service_disable_streams(void)
{
    int ret;

    if (g_wakeup_state.in_stream_enabled) {
        ret = acomp_wakeup_stream_ch_disable(WAKEUP_AUDIO_IN_STREAM_CH_INDEX);
        if (ret != ACOMP_ERR_OK) {
            LOGW("acomp_wakeup_stream_ch_disable(in) returned %d", ret);
        }
        g_wakeup_state.in_stream_enabled = false;
    }

    if (g_wakeup_state.out_stream_enabled) {
        ret = acomp_wakeup_stream_ch_disable(WAKEUP_SERVICE_OUT_STREAM_CH_INDEX);
        if (ret != ACOMP_ERR_OK) {
            LOGW("acomp_wakeup_stream_ch_disable(out) returned %d", ret);
        }
        g_wakeup_state.out_stream_enabled = false;
    }
}

static void wakeup_service_deinit_acomp(void)
{
    int ret;

    if (g_wakeup_state.acomp_ready) {
        ret = acomp_wakeup_remove_callback(wakeup_service_event_handler);
        if (ret != ACOMP_ERR_OK) {
            LOGW("acomp_wakeup_remove_callback returned %d", ret);
        }
        ret = acomp_wakeup_deinit();
        if (ret != ACOMP_ERR_OK) {
            LOGW("acomp_wakeup_deinit returned %d", ret);
        }
        g_wakeup_state.acomp_ready = false;
    }
}

static void wakeup_service_event_handler(uint32_t event, void *event_data, uint32_t event_data_len, void *priv)
{
    wakeup_service_result_t *result;
    uint32_t i;

    (void)priv;

    if (!algo_state_is_running(g_wakeup_state.state)) {
        return;
    }

    result = psram_malloc(sizeof(*result));
    if (result == NULL) {
        LOGE("psram_malloc wakeup service result failed");
        return;
    }

    memset(result, 0, sizeof(*result));
    result->main_keyword = -1;

    if (event & WAKEUP_CB_EVENT_ENGINE_RLT) {
        result->type = WAKEUP_SERVICE_EVENT_RESULT;
        if (event_data != NULL) {
            wakeup_service_copy_text(result->raw_text, sizeof(result->raw_text), (const char *)event_data);
            wakeup_service_parse_result_json((const char *)event_data, result);
        }
        goto dispatch;
    }

    if (event & WAKEUP_CB_EVENT_ENGINE_TIMEOUT) {
        result->type = WAKEUP_SERVICE_EVENT_TIMEOUT;
        goto dispatch;
    }

    if (event & WAKEUP_CB_EVENT_ENGINE_ANGLE) {
        result->type = WAKEUP_SERVICE_EVENT_ANGLE;
        result->angle_count = event_data_len / sizeof(int16_t);
        if (result->angle_count > WAKEUP_SERVICE_ANGLE_MAX_CNT) {
            result->angle_count = WAKEUP_SERVICE_ANGLE_MAX_CNT;
        }
        for (i = 0; i < result->angle_count; i++) {
            result->angles[i] = ((int16_t *)event_data)[i];
        }
        goto dispatch;
    }

    if (event & WAKEUP_CB_EVENT_STREAM_UPDATE) {
        result->type = WAKEUP_SERVICE_EVENT_STREAM_UPDATE;
        if (g_wakeup_state.rx_sem != NULL) {
            xSemaphoreGive(g_wakeup_state.rx_sem);
        }
        goto dispatch;
    }

    if (event & WAKEUP_CB_EVENT_ENGINE_SWITCH_MODE) {
        result->type = WAKEUP_SERVICE_EVENT_SWITCH_MODE;
        if (event_data != NULL) {
            result->algo_mode = *((int *)event_data);
        }
        goto dispatch;
    }

    psram_free(result);
    return;

dispatch:
    wakeup_service_dispatch(result);
    psram_free(result);
}

static void wakeup_service_out_stream_process(uint8_t *data, int len)
{
    struct wakeup_service_audio_out_node *n;
    int frame_size = WAKEUP_SERVICE_OUT_ONE_CHANNEL_SIZE * WAKEUP_SERVICE_OUT_REC_CHANNELS;

    for (int j = 0; j < len / frame_size; j++) {
        short rec_buf[WAKEUP_SERVICE_OUT_REC_FRM_SAMPS] = {0};
        short(*uac_rec)[WAKEUP_SERVICE_OUT_REC_CHANNELS] =
            (short(*)[WAKEUP_SERVICE_OUT_REC_CHANNELS])((uint8_t *)data + frame_size * j);
        for (int i = 0; i < WAKEUP_SERVICE_OUT_REC_FRM_SAMPS; i++) {
            rec_buf[i] = uac_rec[i][3];
        }

        for (n = g_wakeup_state.audio_out_cb_head; n != NULL; n = n->next) {
            n->cb(rec_buf, WAKEUP_SERVICE_OUT_ONE_CHANNEL_SIZE);
        }
    }
}

static void wakeup_service_out_task(void *pvParameters)
{
    uint8_t *buffer;
    uint32_t len;
    uint16_t desc_idx;
    int ret;
    struct wakeup_service_raw_stream_node *raw_node;

    (void)pvParameters;

    while (1) {
        if (g_wakeup_state.rx_sem != NULL) {
            xSemaphoreTake(g_wakeup_state.rx_sem, pdMS_TO_TICKS(50));
        } else {
            vTaskDelay(pdMS_TO_TICKS(5));
        }

        while (1) {
            buffer = acomp_wakeup_stream_rx_buffer_get(WAKEUP_SERVICE_OUT_STREAM_CH_INDEX, &len, &desc_idx);
            if (buffer == NULL || len == 0) {
                break;
            }

            wakeup_service_out_stream_process(buffer, len);

            for (raw_node = g_wakeup_state.raw_stream_cb_head; raw_node != NULL; raw_node = raw_node->next) {
                raw_node->cb(buffer, len);
            }

            ret = acomp_wakeup_stream_rx_buffer_release(WAKEUP_SERVICE_OUT_STREAM_CH_INDEX, desc_idx, len, buffer);
            if (ret != ACOMP_ERR_OK) {
                LOGW("Failed to release out stream buffer: %d", ret);
            }
        }

        if (!g_wakeup_state.out_task_running) {
            break;
        }
    }

    g_wakeup_state.out_task_handle = NULL;
    vTaskDelete(NULL);
}

static int wakeup_service_start_out_task(void)
{
    if (g_wakeup_state.out_task_running) {
        return 0;
    }

    g_wakeup_state.out_task_running = true;
    BaseType_t ret = xTaskCreate(wakeup_service_out_task, "wakeup_out", 4096, NULL, 9,
                                 &g_wakeup_state.out_task_handle);
    if (ret != pdPASS) {
        LOGE("Failed to create wakeup out task");
        g_wakeup_state.out_task_running = false;
        return -1;
    }
    return 0;
}

static void wakeup_service_stop_out_task(void)
{
    if (g_wakeup_state.out_task_handle == NULL) {
        return;
    }

    g_wakeup_state.out_task_running = false;
    if (g_wakeup_state.rx_sem != NULL) {
        xSemaphoreGive(g_wakeup_state.rx_sem);
    }

    while (g_wakeup_state.out_task_handle != NULL) {
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}

int wakeup_service_init(const wakeup_service_config_t *config)
{
    if (config == NULL) {
        return -1;
    }

    if (g_wakeup_state.initialized) {
        wakeup_service_set_config(config);
        if (g_wakeup_state.state == ALGO_STATE_UNINIT) {
            g_wakeup_state.state = ALGO_STATE_STOPPED;
        }
        return 0;
    }

    memset(&g_wakeup_state, 0, sizeof(g_wakeup_state));
    wakeup_service_set_config(config);
    g_wakeup_state.initialized = true;
    g_wakeup_state.state = ALGO_STATE_STOPPED;
    g_wakeup_state.sensitivity_level = WAKEUP_SERVICE_SENSITIVITY_LEVEL_1;
    return 0;
}

static int wakeup_service_apply_sensitivity(wakeup_service_sensitivity_level_t level)
{
    static const int level_remap[] = {
        [WAKEUP_SERVICE_SENSITIVITY_LEVEL_0] = ACOMP_WAKEUP_THRESHOLD_LEVEL_1,
        [WAKEUP_SERVICE_SENSITIVITY_LEVEL_1] = ACOMP_WAKEUP_THRESHOLD_LEVEL_2,
        [WAKEUP_SERVICE_SENSITIVITY_LEVEL_2] = ACOMP_WAKEUP_THRESHOLD_LEVEL_3,
    };

    if (level > WAKEUP_SERVICE_SENSITIVITY_LEVEL_2) {
        return -1;
    }

    return acomp_wakeup_set_threshold(level_remap[level]);
}

static int wakeup_service_apply_fan_state(bool fan_on)
{
    return acomp_wakeup_set_fan_state(fan_on);
}

int wakeup_service_start(void)
{
    int ret;

    if (!g_wakeup_state.initialized) {
        return -1;
    }

    if (algo_state_is_running(g_wakeup_state.state)) {
        return 0;
    }

    if (g_wakeup_state.state == ALGO_STATE_STARTING || g_wakeup_state.state == ALGO_STATE_STOPPING) {
        return -1;
    }

    g_wakeup_state.state = ALGO_STATE_STARTING;
    ret = wakeup_service_prepare_runtime();
    if (ret != 0) {
        goto err_state;
    }

    ret = wakeup_audio_in_frame_cb_register(wakeup_service_audio_in_frame_cb,
                                            NULL);
    if (ret != 0) {
        goto err_runtime;
    }

    ret = wakeup_service_prepare_remote();
    if (ret != ACOMP_ERR_OK) {
        LOGE("acomp_wakeup_prepare failed: %d", ret);
        goto err_unregister_audio_cb;
    }

    if (g_wakeup_state.sensitivity_configured) {
        ret = wakeup_service_apply_sensitivity(g_wakeup_state.sensitivity_level);
        if (ret != ACOMP_ERR_OK) {
            LOGE("wakeup_service_apply_sensitivity failed: %d", ret);
            goto err_cleanup;
        }
    }

    if (g_wakeup_state.fan_state_configured) {
        ret = wakeup_service_apply_fan_state(g_wakeup_state.fan_on);
        if (ret != ACOMP_ERR_OK) {
            LOGE("wakeup_service_apply_fan_state failed: %d", ret);
            goto err_cleanup;
        }
    }

    ret = acomp_wakeup_start();
    if (ret != ACOMP_ERR_OK) {
        LOGE("acomp_wakeup_start failed: %d", ret);
        goto err_cleanup;
    }

    ret = acomp_wakeup_set_algo_mode(ACOMP_WAKEUP_ALGO_MODE_WAKEUP);
    if (ret != ACOMP_ERR_OK) {
        LOGE("acomp_wakeup_set_algo_mode failed: %d", ret);
        goto err_stop_remote;
    }

    ret = wakeup_service_start_out_task();
    if (ret != 0) {
        goto err_stop_remote;
    }

    ret = wakeup_audio_in_start();
    if (ret != 0) {
        goto err_stop_audio;
    }

    g_wakeup_state.generation++;
    g_wakeup_state.state = ALGO_STATE_RUNNING;
    return 0;

err_stop_audio:
    wakeup_audio_in_stop();
err_stop_remote:
    (void)acomp_wakeup_stop();
err_cleanup:
    (void)acomp_wakeup_cleanup();
    wakeup_service_stop_out_task();
err_unregister_audio_cb:
    (void)wakeup_audio_in_frame_cb_unregister(wakeup_service_audio_in_frame_cb,
                                              NULL);
err_runtime:
    wakeup_service_disable_streams();
err_state:
    g_wakeup_state.state = ALGO_STATE_ERROR;
    return ret;
}

int wakeup_service_stop(void)
{
    int ret;

    if (!g_wakeup_state.initialized) {
        return -1;
    }

    if (g_wakeup_state.state == ALGO_STATE_UNINIT || g_wakeup_state.state == ALGO_STATE_STOPPED) {
        (void)wakeup_audio_in_frame_cb_unregister(wakeup_service_audio_in_frame_cb,
                                                  NULL);
        wakeup_service_stop_out_task();
        wakeup_service_disable_streams();
        g_wakeup_state.state = ALGO_STATE_STOPPED;
        return 0;
    }

    if (g_wakeup_state.state == ALGO_STATE_STOPPING) {
        return 0;
    }

    g_wakeup_state.state = ALGO_STATE_STOPPING;
    g_wakeup_state.generation++;

    wakeup_audio_in_stop();
    (void)wakeup_audio_in_frame_cb_unregister(wakeup_service_audio_in_frame_cb,
                                              NULL);

    ret = acomp_wakeup_stop();
    if (ret != ACOMP_ERR_OK) {
        LOGW("acomp_wakeup_stop returned %d", ret);
    }

    ret = acomp_wakeup_cleanup();
    if (ret != ACOMP_ERR_OK) {
        LOGW("acomp_wakeup_cleanup returned %d", ret);
    }

    wakeup_service_stop_out_task();
    wakeup_service_disable_streams();
    g_wakeup_state.state = ALGO_STATE_STOPPED;
    return 0;
}

int wakeup_service_deinit(void)
{
    if (!g_wakeup_state.initialized) {
        return 0;
    }

    (void)wakeup_service_stop();
    wakeup_service_deinit_acomp();
    if (g_wakeup_state.rx_sem != NULL) {
        vSemaphoreDelete(g_wakeup_state.rx_sem);
        g_wakeup_state.rx_sem = NULL;
    }

    g_wakeup_state.initialized = false;
    g_wakeup_state.state = ALGO_STATE_UNINIT;
    return 0;
}

bool wakeup_service_is_running(void)
{
    return algo_state_is_running(g_wakeup_state.state);
}

algo_state_t wakeup_service_get_state(void)
{
    return g_wakeup_state.state;
}

int wakeup_service_sensitivity_set(wakeup_service_sensitivity_level_t level)
{
    wakeup_service_sensitivity_level_t old_level;
    bool old_configured;
    int ret;

    if (level > WAKEUP_SERVICE_SENSITIVITY_LEVEL_2) {
        return -1;
    }

    old_level = g_wakeup_state.sensitivity_level;
    old_configured = g_wakeup_state.sensitivity_configured;
    g_wakeup_state.sensitivity_level = level;
    g_wakeup_state.sensitivity_configured = true;

    if (!algo_state_is_running(g_wakeup_state.state)) {
        LOGI("wakeup sensitivity pending set to %d", level);
        return 0;
    }

    ret = wakeup_service_apply_sensitivity(level);
    if (ret != ACOMP_ERR_OK) {
        g_wakeup_state.sensitivity_level = old_level;
        g_wakeup_state.sensitivity_configured = old_configured;
        LOGE("wakeup sensitivity apply failed: %d", ret);
        return ret;
    }

    LOGI("wakeup sensitivity set to %d", level);
    return 0;
}

wakeup_service_sensitivity_level_t wakeup_service_sensitivity_get(void)
{
    return g_wakeup_state.sensitivity_level;
}

int wakeup_service_fan_state_set(bool fan_on)
{
    bool old_fan_on;
    bool old_configured;
    int ret;

    if (!g_wakeup_state.initialized) {
        return -1;
    }

    old_fan_on = g_wakeup_state.fan_on;
    old_configured = g_wakeup_state.fan_state_configured;
    g_wakeup_state.fan_on = fan_on;
    g_wakeup_state.fan_state_configured = true;

    if (!algo_state_is_running(g_wakeup_state.state)) {
        LOGI("wakeup fan state pending set to %d", fan_on);
        return 0;
    }

    ret = wakeup_service_apply_fan_state(fan_on);
    if (ret != ACOMP_ERR_OK) {
        g_wakeup_state.fan_on = old_fan_on;
        g_wakeup_state.fan_state_configured = old_configured;
        LOGE("wakeup fan state apply failed: %d", ret);
        return ret;
    }

    LOGI("wakeup fan state set to %d", fan_on);
    return 0;
}

bool wakeup_service_fan_state_get(void)
{
    return g_wakeup_state.fan_on;
}

int wakeup_service_audio_out_cb_register(struct wakeup_service_audio_out_node *entry)
{
    if (entry == NULL || entry->cb == NULL) {
        return -1;
    }
    entry->next = g_wakeup_state.audio_out_cb_head;
    g_wakeup_state.audio_out_cb_head = entry;
    return 0;
}

int wakeup_service_audio_out_cb_unregister(struct wakeup_service_audio_out_node *entry)
{
    struct wakeup_service_audio_out_node **pp = &g_wakeup_state.audio_out_cb_head;

    while (*pp) {
        if (*pp == entry) {
            *pp = entry->next;
            entry->next = NULL;
            return 0;
        }
        pp = &(*pp)->next;
    }
    return -1;
}

int wakeup_service_result_cb_register(struct wakeup_service_result_node *entry)
{
    if (entry == NULL || entry->cb == NULL) {
        return -1;
    }

    entry->next = g_wakeup_state.result_cb_head;
    g_wakeup_state.result_cb_head = entry;
    return 0;
}

int wakeup_service_result_cb_unregister(struct wakeup_service_result_node *entry)
{
    struct wakeup_service_result_node **pp = &g_wakeup_state.result_cb_head;

    while (*pp) {
        if (*pp == entry) {
            *pp = entry->next;
            entry->next = NULL;
            return 0;
        }
        pp = &(*pp)->next;
    }
    return -1;
}

int wakeup_service_raw_stream_cb_register(struct wakeup_service_raw_stream_node *entry)
{
    if (entry == NULL || entry->cb == NULL) {
        return -1;
    }

    entry->next = g_wakeup_state.raw_stream_cb_head;
    g_wakeup_state.raw_stream_cb_head = entry;
    return 0;
}

int wakeup_service_raw_stream_cb_unregister(struct wakeup_service_raw_stream_node *entry)
{
    struct wakeup_service_raw_stream_node **pp = &g_wakeup_state.raw_stream_cb_head;

    while (*pp) {
        if (*pp == entry) {
            *pp = entry->next;
            entry->next = NULL;
            return 0;
        }
        pp = &(*pp)->next;
    }
    return -1;
}
