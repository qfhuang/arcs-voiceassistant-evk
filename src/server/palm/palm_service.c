#include "palm_service.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define TAG "palm_srv"

#include "lisa_log.h"
#include "pdk_msg.h"
#include "sysheap.h"

#define PALM_SERVICE_STREAM_CH_INDEX 0
#define PALM_SERVICE_STREAM_CH_NAME "stream.palm_image"
#define PALM_SERVICE_MAX_WIDTH 320U
#define PALM_SERVICE_MAX_HEIGHT 240U
#define PALM_SERVICE_STREAM_BUF_SIZE \
    (PALM_SERVICE_MAX_WIDTH * PALM_SERVICE_MAX_HEIGHT * 3U + sizeof(acomp_palm_input_frame_t))
#define PALM_SERVICE_STREAM_DESC_COUNT 2

typedef struct {
    bool initialized;
    bool acomp_ready;
    bool stream_enabled;
    uint32_t generation;
    algo_state_t state;
    palm_service_config_t config;
    palm_service_result_t result;
} palm_service_state_t;

static palm_service_state_t g_palm_state = {0};

static int palm_service_frame_expected_len(const palm_service_frame_t *frame, uint32_t *expected_len)
{
    uint64_t pixels;
    uint64_t length;
    uint32_t bytes_per_pixel;

    if (frame == NULL || expected_len == NULL || frame->width == 0U || frame->height == 0U ||
        frame->width > PALM_SERVICE_MAX_WIDTH || frame->height > PALM_SERVICE_MAX_HEIGHT) {
        return -1;
    }

    switch (frame->format) {
    case ACOMP_PALM_PIX_FMT_BGR888:
        bytes_per_pixel = 3U;
        break;
    case ACOMP_PALM_PIX_FMT_YUV422_YUYV_PACKED:
        if ((frame->width & 1U) != 0U) {
            return -1;
        }
        bytes_per_pixel = 2U;
        break;
    case ACOMP_PALM_PIX_FMT_RGB565:
        bytes_per_pixel = 2U;
        break;
    default:
        return -1;
    }

    pixels = (uint64_t)frame->width * (uint64_t)frame->height;
    length = pixels * bytes_per_pixel;
    if (length > UINT32_MAX) {
        return -1;
    }

    *expected_len = (uint32_t)length;
    return 0;
}

static void palm_service_map_resources(acomp_palm_resource_config_t *dst,
                                       const palm_service_resources_t *src)
{
    if (dst == NULL || src == NULL) {
        return;
    }

    dst->detect.storage = (acomp_palm_res_storage_t)src->detect.storage;
    dst->detect.addr = src->detect.addr;
    dst->detect.size = src->detect.size;
    dst->verify.storage = (acomp_palm_res_storage_t)src->verify.storage;
    dst->verify.addr = src->verify.addr;
    dst->verify.size = src->verify.size;
}

static void palm_service_dispatch(const palm_service_result_t *result)
{
    if (g_palm_state.config.result_cb != NULL) {
        g_palm_state.config.result_cb(result, g_palm_state.config.user_data);
    }

    if (result != NULL) {
        uint32_t msg_id = result->has_palm ? PDK_MSG_PALM_RESULT : PDK_MSG_PALM_NO_PALM;

        if (pdk_msg_pub(msg_id, (void *)result, sizeof(*result)) != 0) {
            LOGW("pdk_msg_pub failed: %u", msg_id);
        }
    }
}

static void palm_service_result_handler(uint32_t event, void *event_data, uint32_t event_data_len, void *priv)
{
    palm_service_result_t *result;
    acomp_palm_result_info_t *info;
    acomp_palm_result_t *max_result;
    uint32_t i;
    int align_count;

    (void)event_data_len;
    (void)priv;

    if (!algo_state_is_running(g_palm_state.state) ||
        (event & PALM_CB_EVENT_ENGINE_RLT) == 0 || event_data == NULL) {
        return;
    }

    result = &g_palm_state.result;
    memset(result, 0, sizeof(*result));
    info = (acomp_palm_result_info_t *)event_data;
    result->results_count = info->results_cnt;
    result->max_palm_index = info->max_area_results_index;
    result->has_palm = info->results_cnt > 0;

    if (!result->has_palm) {
        palm_service_dispatch(result);
        return;
    }

    if (result->max_palm_index >= result->results_count) {
        result->max_palm_index = 0;
    }

    max_result = &info->results[result->max_palm_index];
    result->palm_rect.x = max_result->palm_rect.x;
    result->palm_rect.y = max_result->palm_rect.y;
    result->palm_rect.w = max_result->palm_rect.w;
    result->palm_rect.h = max_result->palm_rect.h;
    result->palm_score = max_result->palm_score;
    result->palm_id = max_result->palm_id;

    align_count = max_result->n_align_point;
    if (align_count > ACOMP_PALM_MAX_ALIGN_CNT) {
        align_count = ACOMP_PALM_MAX_ALIGN_CNT;
    }
    if (align_count < 0) {
        align_count = 0;
    }
    result->align_point_count = align_count;
    for (i = 0; i < (uint32_t)align_count; i++) {
        result->align_points[i].x = max_result->align_points[i].x;
        result->align_points[i].y = max_result->align_points[i].y;
        result->align_points[i].score = max_result->align_points[i].score;
        result->align_points[i].visable = max_result->align_points[i].visable;
    }

    result->feature_count = max_result->feature_cnt;
    if (result->feature_count > ACOMP_PALM_MAX_FEATURE_CNT) {
        result->feature_count = ACOMP_PALM_MAX_FEATURE_CNT;
    }
    if (result->feature_count < 0) {
        result->feature_count = 0;
    }
    if (result->feature_count > 0) {
        memcpy(result->features, max_result->features, sizeof(float) * (uint32_t)result->feature_count);
    }

    result->compare_count = max_result->compare_cnt;
    if (result->compare_count > ACOMP_PALM_MAX_RESULT_CNT) {
        result->compare_count = ACOMP_PALM_MAX_RESULT_CNT;
    }
    if (result->compare_count < 0) {
        result->compare_count = 0;
    }
    for (i = 0; i < (uint32_t)result->compare_count; i++) {
        result->compare_scores[i] = max_result->compare_scores[i];
    }

    palm_service_dispatch(result);
}

static int palm_service_ensure_acomp_ready(void)
{
    int ret;

    if (g_palm_state.acomp_ready) {
        return 0;
    }

    ret = acomp_palm_init();
    if (ret != ACOMP_ERR_OK) {
        LOGE("acomp_palm_init failed: %d", ret);
        return ret;
    }

    ret = acomp_palm_add_callback(PALM_CB_EVENT_ENGINE_RLT, palm_service_result_handler, NULL);
    if (ret != ACOMP_ERR_OK) {
        LOGE("acomp_palm_add_callback failed: %d", ret);
        (void)acomp_palm_deinit();
        return ret;
    }
    g_palm_state.acomp_ready = true;
    return 0;
}

static int palm_service_prepare_runtime(void)
{
    int ret;
    acomp_stream_chn_create_desc_t desc = {
        .cname = PALM_SERVICE_STREAM_CH_NAME,
        .direction = ACOMP_STREAM_DIRECTION_M2R,
        .index = PALM_SERVICE_STREAM_CH_INDEX,
        .buffer_size = PALM_SERVICE_STREAM_BUF_SIZE,
        .num_descs = PALM_SERVICE_STREAM_DESC_COUNT,
        .kick_policy = 1,
    };

    ret = palm_service_ensure_acomp_ready();
    if (ret != 0) {
        return ret;
    }

    if (!g_palm_state.stream_enabled) {
        ret = acomp_palm_stream_ch_enable(PALM_SERVICE_STREAM_CH_INDEX, &desc);
        if (ret != ACOMP_ERR_OK) {
            LOGE("acomp_palm_stream_ch_enable failed: %d", ret);
            return ret;
        }
        g_palm_state.stream_enabled = true;
    }

    return 0;
}

static void palm_service_disable_stream(void)
{
    int ret;

    if (g_palm_state.stream_enabled) {
        ret = acomp_palm_stream_ch_disable(PALM_SERVICE_STREAM_CH_INDEX);
        if (ret != ACOMP_ERR_OK) {
            LOGW("acomp_palm_stream_ch_disable returned %d", ret);
        }
        g_palm_state.stream_enabled = false;
    }
}

static void palm_service_deinit_acomp(void)
{
    int ret;

    if (g_palm_state.acomp_ready) {
        ret = acomp_palm_remove_callback(palm_service_result_handler);
        if (ret != ACOMP_ERR_OK) {
            LOGW("acomp_palm_remove_callback returned %d", ret);
        }
        ret = acomp_palm_deinit();
        if (ret != ACOMP_ERR_OK) {
            LOGW("acomp_palm_deinit returned %d", ret);
        }
        g_palm_state.acomp_ready = false;
    }
}

int palm_service_init(const palm_service_config_t *config)
{
    if (config == NULL) {
        return -1;
    }

    if (g_palm_state.initialized) {
        g_palm_state.config = *config;
        if (g_palm_state.state == ALGO_STATE_UNINIT) {
            g_palm_state.state = ALGO_STATE_STOPPED;
        }
        return 0;
    }

    memset(&g_palm_state, 0, sizeof(g_palm_state));
    g_palm_state.config = *config;
    g_palm_state.initialized = true;
    g_palm_state.state = ALGO_STATE_STOPPED;
    return 0;
}

int palm_service_start(void)
{
    acomp_palm_resource_config_t acomp_resources = {0};
    int ret;

    if (!g_palm_state.initialized) {
        return -1;
    }

    if (algo_state_is_running(g_palm_state.state)) {
        return 0;
    }

    if (g_palm_state.state == ALGO_STATE_STARTING || g_palm_state.state == ALGO_STATE_STOPPING) {
        return -1;
    }

    g_palm_state.state = ALGO_STATE_STARTING;

    ret = palm_service_prepare_runtime();
    if (ret != 0) {
        goto err_state;
    }

    if (g_palm_state.config.resources != NULL) {
        palm_service_map_resources(&acomp_resources, g_palm_state.config.resources);
        ret = acomp_palm_prepare_with_resources(&acomp_resources);
    } else {
        ret = acomp_palm_prepare();
    }
    if (ret != ACOMP_ERR_OK) {
        LOGE("acomp_palm_prepare failed: %d", ret);
        goto err_runtime;
    }

    ret = acomp_palm_start();
    if (ret != ACOMP_ERR_OK) {
        LOGE("acomp_palm_start failed: %d", ret);
        goto err_cleanup;
    }

    if (g_palm_state.config.detect_score_threshold > 0.0f) {
        const acomp_palm_param_t param = {
            .key = PARAM_PALM_DETECT_OUT_THRES,
            .value = g_palm_state.config.detect_score_threshold,
        };

        ret = acomp_palm_params_set(&param, 1);
        if (ret != ACOMP_ERR_OK) {
            LOGW("acomp_palm_params_set returned %d", ret);
        }
    }

    g_palm_state.generation++;
    g_palm_state.state = ALGO_STATE_RUNNING;
    return 0;

err_cleanup:
    (void)acomp_palm_cleanup();
err_runtime:
    palm_service_disable_stream();
err_state:
    g_palm_state.state = ALGO_STATE_ERROR;
    return ret;
}

int palm_service_stop(void)
{
    int ret;
    algo_state_t previous_state;

    if (!g_palm_state.initialized) {
        return -1;
    }

    if (g_palm_state.state == ALGO_STATE_STOPPING) {
        return 0;
    }

    if (g_palm_state.state == ALGO_STATE_UNINIT || g_palm_state.state == ALGO_STATE_STOPPED) {
        palm_service_disable_stream();
        g_palm_state.state = ALGO_STATE_STOPPED;
        return 0;
    }

    previous_state = g_palm_state.state;
    g_palm_state.state = ALGO_STATE_STOPPING;
    g_palm_state.generation++;

    if (previous_state == ALGO_STATE_RUNNING) {
        ret = acomp_palm_stop();
        if (ret != ACOMP_ERR_OK) {
            LOGW("acomp_palm_stop returned %d", ret);
        }
    }

    ret = acomp_palm_cleanup();
    if (ret != ACOMP_ERR_OK) {
        LOGW("acomp_palm_cleanup returned %d", ret);
    }

    palm_service_disable_stream();
    g_palm_state.state = ALGO_STATE_STOPPED;
    return 0;
}

int palm_service_deinit(void)
{
    if (!g_palm_state.initialized) {
        return 0;
    }

    (void)palm_service_stop();
    palm_service_deinit_acomp();
    g_palm_state.initialized = false;
    g_palm_state.state = ALGO_STATE_UNINIT;
    return 0;
}

int palm_service_submit_frame(const palm_service_frame_t *frame)
{
    uint8_t *buffer;
    uint32_t buf_len = 0;
    uint16_t desc_idx = 0;
    uint32_t expected_len;
    uint32_t submit_len;
    acomp_palm_input_frame_t *palm_frame;

    if (frame == NULL || frame->data == NULL || frame->length == 0) {
        return -1;
    }
    if (palm_service_frame_expected_len(frame, &expected_len) != 0 || frame->length != expected_len) {
        return -1;
    }

    if (!algo_state_is_running(g_palm_state.state) || !g_palm_state.stream_enabled) {
        return -1;
    }

    submit_len = sizeof(*palm_frame) + frame->length;
    buffer = acomp_palm_stream_tx_buffer_alloc(PALM_SERVICE_STREAM_CH_INDEX, &buf_len, &desc_idx);
    if (buffer == NULL || buf_len < submit_len) {
        return -1;
    }

    palm_frame = (acomp_palm_input_frame_t *)buffer;
    palm_frame->format = frame->format;
    palm_frame->index = frame->index;
    palm_frame->width = frame->width;
    palm_frame->height = frame->height;
    palm_frame->length = frame->length;
    memset(palm_frame->resv, 0, sizeof(palm_frame->resv));
    memcpy(palm_frame->data, frame->data, frame->length);
    acomp_palm_stream_tx_buffer_submit(PALM_SERVICE_STREAM_CH_INDEX, buffer, submit_len, desc_idx);

    return 0;
}

int palm_service_load_features(const acomp_palm_feature_result_t *features, uint32_t count)
{
    int ret;

    if (features == NULL || count == 0U || count > ACOMP_PALM_MAX_RESULT_CNT) {
        return -1;
    }

    if (!g_palm_state.initialized || !algo_state_is_running(g_palm_state.state)) {
        return -1;
    }

    ret = acomp_palm_features_load(features, count);
    if (ret != ACOMP_ERR_OK) {
        LOGE("acomp_palm_features_load failed: %d", ret);
        return ret;
    }

    return 0;
}

bool palm_service_is_running(void)
{
    return algo_state_is_running(g_palm_state.state);
}

algo_state_t palm_service_get_state(void)
{
    return g_palm_state.state;
}
