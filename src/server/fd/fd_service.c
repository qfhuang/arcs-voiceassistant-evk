#include "fd_service.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define TAG "fd_srv"

#include "lisa_log.h"
#include "pdk_msg.h"
#include "sysheap.h"

#define FD_SERVICE_STREAM_CH_INDEX 0
#define FD_SERVICE_STREAM_CH_NAME "stream.fd_image"
#define FD_SERVICE_STREAM_BUF_SIZE (320 * 240 * 2 + sizeof(acomp_fd_input_frame_t))
#define FD_SERVICE_STREAM_DESC_COUNT 2

typedef struct {
    bool initialized;
    bool acomp_ready;
    bool stream_enabled;
    uint32_t generation;
    algo_state_t state;
    fd_service_config_t config;
    fd_service_result_t result;
} fd_service_state_t;

static fd_service_state_t g_fd_state = {0};

static void fd_service_map_resources(acomp_fd_resource_config_t *dst, const fd_service_resources_t *src)
{
    if (dst == NULL || src == NULL) {
        return;
    }

    dst->detect.storage = (acomp_fd_res_storage_t)src->detect.storage;
    dst->detect.addr = src->detect.addr;
    dst->detect.size = src->detect.size;
    dst->align.storage = (acomp_fd_res_storage_t)src->align.storage;
    dst->align.addr = src->align.addr;
    dst->align.size = src->align.size;
    dst->live.storage = (acomp_fd_res_storage_t)src->live.storage;
    dst->live.addr = src->live.addr;
    dst->live.size = src->live.size;
    dst->verify.storage = (acomp_fd_res_storage_t)src->verify.storage;
    dst->verify.addr = src->verify.addr;
    dst->verify.size = src->verify.size;
}

static void fd_service_dispatch(const fd_service_result_t *result)
{
    if (g_fd_state.config.result_cb != NULL) {
        g_fd_state.config.result_cb(result, g_fd_state.config.user_data);
    }

    if (result != NULL) {
        uint32_t msg_id = result->has_face ? PDK_MSG_FD_RESULT : PDK_MSG_FD_NO_FACE;

        if (pdk_msg_pub(msg_id, (void *)result, sizeof(*result)) != 0) {
            LOGW("pdk_msg_pub failed: %u", msg_id);
        }
    }
}

static void fd_service_result_handler(uint32_t event, void *event_data, uint32_t event_data_len, void *priv)
{
    fd_service_result_t *result;
    acomp_fd_result_info_t *info;
    acomp_fd_result_t *max_result;
    uint32_t i;

    (void)event_data_len;
    (void)priv;

    if (!algo_state_is_running(g_fd_state.state) || (event & FD_CB_EVENT_ENGINE_RLT) == 0 || event_data == NULL) {
        return;
    }

    result = &g_fd_state.result;
    memset(result, 0, sizeof(*result));
    info = (acomp_fd_result_info_t *)event_data;
    result->results_count = info->results_cnt;
    result->max_face_index = info->max_area_results_index;
    result->has_face = info->results_cnt > 0;

    if (!result->has_face) {
        fd_service_dispatch(result);
        return;
    }

    if (result->max_face_index >= result->results_count) {
        result->max_face_index = 0;
    }

    max_result = &info->results[result->max_face_index];
    result->face_rect.x = max_result->face_rect.x;
    result->face_rect.y = max_result->face_rect.y;
    result->face_rect.w = max_result->face_rect.w;
    result->face_rect.h = max_result->face_rect.h;
    result->face_score = max_result->face_score;
    result->align_point_count = max_result->n_align_point;
    result->pose.yaw = max_result->pose.yaw;
    result->pose.pitch = max_result->pose.pitch;
    result->pose.roll = max_result->pose.roll;
    result->live_result.status = max_result->live_result.status;
    result->live_result.scores[0] = max_result->live_result.scores[0];
    result->live_result.scores[1] = max_result->live_result.scores[1];
    result->face_id = max_result->face_id;
    result->feature_count = max_result->feature_cnt;
    if (result->feature_count > ACOMP_FD_MAX_FEATURE_CNT) {
        result->feature_count = ACOMP_FD_MAX_FEATURE_CNT;
    }
    if (result->feature_count > 0) {
        memcpy(result->features, max_result->features, sizeof(float) * (uint32_t)result->feature_count);
    }
    result->compare_count = max_result->compare_cnt;

    if (result->compare_count > ACOMP_FD_MAX_RESULT_CNT) {
        result->compare_count = ACOMP_FD_MAX_RESULT_CNT;
    }
    for (i = 0; i < (uint32_t)result->compare_count; i++) {
        result->compare_scores[i] = max_result->compare_scores[i];
    }

    fd_service_dispatch(result);
}

static int fd_service_ensure_acomp_ready(void)
{
    int ret;

    if (g_fd_state.acomp_ready) {
        return 0;
    }

    ret = acomp_fd_init();
    if (ret != ACOMP_ERR_OK) {
        LOGE("acomp_fd_init failed: %d", ret);
        return ret;
    }

    ret = acomp_fd_add_callback(FD_CB_EVENT_ENGINE_RLT, fd_service_result_handler, NULL);
    if (ret != ACOMP_ERR_OK) {
        LOGE("acomp_fd_add_callback failed: %d", ret);
        acomp_fd_deinit();
        return ret;
    }
    g_fd_state.acomp_ready = true;
    return 0;
}

static int fd_service_prepare_runtime(void)
{
    int ret;
    acomp_stream_chn_create_desc_t desc = {
        .cname = FD_SERVICE_STREAM_CH_NAME,
        .direction = ACOMP_STREAM_DIRECTION_M2R,
        .index = FD_SERVICE_STREAM_CH_INDEX,
        .buffer_size = FD_SERVICE_STREAM_BUF_SIZE,
        .num_descs = FD_SERVICE_STREAM_DESC_COUNT,
        .kick_policy = 1,
    };

    ret = fd_service_ensure_acomp_ready();
    if (ret != 0) {
        return ret;
    }

    if (!g_fd_state.stream_enabled) {
        ret = acomp_fd_stream_ch_enable(FD_SERVICE_STREAM_CH_INDEX, &desc);
        if (ret != ACOMP_ERR_OK) {
            LOGE("acomp_fd_stream_ch_enable failed: %d", ret);
            return ret;
        }
        g_fd_state.stream_enabled = true;
    }

    return 0;
}

static void fd_service_disable_stream(void)
{
    int ret;

    if (g_fd_state.stream_enabled) {
        ret = acomp_fd_stream_ch_disable(FD_SERVICE_STREAM_CH_INDEX);
        if (ret != ACOMP_ERR_OK) {
            LOGW("acomp_fd_stream_ch_disable returned %d", ret);
        }
        g_fd_state.stream_enabled = false;
    }
}

static void fd_service_deinit_acomp(void)
{
    int ret;

    if (g_fd_state.acomp_ready) {
        ret = acomp_fd_remove_callback(fd_service_result_handler);
        if (ret != ACOMP_ERR_OK) {
            LOGW("acomp_fd_remove_callback returned %d", ret);
        }
        ret = acomp_fd_deinit();
        if (ret != ACOMP_ERR_OK) {
            LOGW("acomp_fd_deinit returned %d", ret);
        }
        g_fd_state.acomp_ready = false;
    }
}

int fd_service_init(const fd_service_config_t *config)
{
    if (config == NULL) {
        return -1;
    }

    if (g_fd_state.initialized) {
        g_fd_state.config = *config;
        if (g_fd_state.state == ALGO_STATE_UNINIT) {
            g_fd_state.state = ALGO_STATE_STOPPED;
        }
        return 0;
    }

    memset(&g_fd_state, 0, sizeof(g_fd_state));
    g_fd_state.config = *config;
    g_fd_state.initialized = true;
    g_fd_state.state = ALGO_STATE_STOPPED;
    return 0;
}

int fd_service_start(void)
{
    acomp_fd_resource_config_t acomp_resources = {0};
    int ret;

    if (!g_fd_state.initialized) {
        return -1;
    }

    if (algo_state_is_running(g_fd_state.state)) {
        return 0;
    }

    if (g_fd_state.state == ALGO_STATE_STARTING || g_fd_state.state == ALGO_STATE_STOPPING) {
        return -1;
    }

    g_fd_state.state = ALGO_STATE_STARTING;

    ret = fd_service_prepare_runtime();
    if (ret != 0) {
        goto err_state;
    }

    if (g_fd_state.config.resources != NULL) {
        fd_service_map_resources(&acomp_resources, g_fd_state.config.resources);
        ret = acomp_fd_prepare_with_resources(&acomp_resources);
    } else {
        ret = acomp_fd_prepare();
    }
    if (ret != ACOMP_ERR_OK) {
        LOGE("acomp_fd_prepare failed: %d", ret);
        goto err_runtime;
    }

    ret = acomp_fd_start();
    if (ret != ACOMP_ERR_OK) {
        LOGE("acomp_fd_start failed: %d", ret);
        goto err_cleanup;
    }

    if (g_fd_state.config.detect_score_threshold > 0.0f) {
        const acomp_fd_param_t param = {
            .key = PARAM_DETECT_OUT_THRES,
            .value = g_fd_state.config.detect_score_threshold,
        };

        ret = acomp_fd_params_set(&param, 1);
        if (ret != ACOMP_ERR_OK) {
            LOGW("acomp_fd_params_set returned %d", ret);
        }
    }

    if (g_fd_state.config.enable_live_detect) {
        const acomp_fd_live_detect_mode_t mode = {
            .enable = true,
            .score_threshold = {
                0.5f,
                g_fd_state.config.live_score_threshold > 0.0f ? g_fd_state.config.live_score_threshold : 0.5f,
            },
        };
        ret = acomp_fd_live_detect_mode_set(&mode);
        if (ret != ACOMP_ERR_OK) {
            LOGW("acomp_fd_live_detect_mode_set returned %d", ret);
        }
    }

    g_fd_state.generation++;
    g_fd_state.state = ALGO_STATE_RUNNING;
    return 0;

err_cleanup:
    (void)acomp_fd_cleanup();
err_runtime:
    fd_service_disable_stream();
err_state:
    g_fd_state.state = ALGO_STATE_ERROR;
    return ret;
}

int fd_service_stop(void)
{
    int ret;

    if (!g_fd_state.initialized) {
        return -1;
    }

    if (g_fd_state.state == ALGO_STATE_UNINIT || g_fd_state.state == ALGO_STATE_STOPPED) {
        fd_service_disable_stream();
        g_fd_state.state = ALGO_STATE_STOPPED;
        return 0;
    }

    if (g_fd_state.state == ALGO_STATE_STOPPING) {
        return 0;
    }

    g_fd_state.state = ALGO_STATE_STOPPING;
    g_fd_state.generation++;

    ret = acomp_fd_stop();
    if (ret != ACOMP_ERR_OK) {
        LOGW("acomp_fd_stop returned %d", ret);
    }

    ret = acomp_fd_cleanup();
    if (ret != ACOMP_ERR_OK) {
        LOGW("acomp_fd_cleanup returned %d", ret);
    }

    fd_service_disable_stream();
    g_fd_state.state = ALGO_STATE_STOPPED;
    return 0;
}

int fd_service_deinit(void)
{
    if (!g_fd_state.initialized) {
        return 0;
    }

    (void)fd_service_stop();
    fd_service_deinit_acomp();
    g_fd_state.initialized = false;
    g_fd_state.state = ALGO_STATE_UNINIT;
    return 0;
}

int fd_service_submit_frame(const fd_service_frame_t *frame)
{
    uint8_t *buffer;
    uint32_t buf_len = 0;
    uint16_t desc_idx = 0;
    acomp_fd_input_frame_t *fd_frame;

    if (frame == NULL || frame->data == NULL || frame->length == 0) {
        return -1;
    }

    if (!algo_state_is_running(g_fd_state.state) || !g_fd_state.stream_enabled) {
        return -1;
    }

    buffer = acomp_fd_stream_tx_buffer_alloc(FD_SERVICE_STREAM_CH_INDEX, &buf_len, &desc_idx);
    if (buffer == NULL || buf_len < sizeof(*fd_frame) + frame->length) {
        /* Stream buffer not available — drop this frame (back-pressure / decimation) */
        return -1;
    }

    fd_frame = (acomp_fd_input_frame_t *)buffer;
    fd_frame->format = frame->format;
    fd_frame->index = frame->index;
    fd_frame->width = frame->width;
    fd_frame->height = frame->height;
    fd_frame->length = frame->length;
    memcpy(fd_frame->data, frame->data, frame->length);
    acomp_fd_stream_tx_buffer_submit(FD_SERVICE_STREAM_CH_INDEX, buffer, buf_len, desc_idx);

    return 0;
}

int fd_service_load_features(const acomp_fd_feature_result_t *features, uint32_t count)
{
    int ret;

    if (features == NULL || count == 0U || count > ACOMP_FD_MAX_RESULT_CNT) {
        return -1;
    }

    if (!g_fd_state.initialized || !algo_state_is_running(g_fd_state.state)) {
        return -1;
    }

    ret = acomp_fd_features_load(features, count);
    if (ret != ACOMP_ERR_OK) {
        LOGE("acomp_fd_features_load failed: %d", ret);
        return ret;
    }

    return 0;
}

bool fd_service_is_running(void)
{
    return algo_state_is_running(g_fd_state.state);
}

algo_state_t fd_service_get_state(void)
{
    return g_fd_state.state;
}
