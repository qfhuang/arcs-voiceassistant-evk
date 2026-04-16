/**
 * @file cloud_stream_mgr.c
 * @brief 云端推流管理抽象层实现
 */

#include "cloud_stream_mgr.h"

#define TAG "cloud_stream"
#include "lisa_log.h"

static const struct cloud_stream_ops *s_cloud_ops;
static cloud_stream_state_cb_t s_state_cb;
static void *s_state_cb_user_data;
static enum cloud_stream_state s_state = CLOUD_STREAM_STATE_IDLE;

static void notify_state(enum cloud_stream_state state)
{
    s_state = state;
    if (s_state_cb) {
        s_state_cb(state, s_state_cb_user_data);
    }
}

int cloud_stream_mgr_register(const struct cloud_stream_ops *ops)
{
    if (!ops) {
        return -1;
    }
    LISA_LOGI(TAG, "register cloud stream ops");
    s_cloud_ops = ops;
    return 0;
}

int cloud_stream_mgr_set_state_cb(cloud_stream_state_cb_t cb, void *user_data)
{
    s_state_cb = cb;
    s_state_cb_user_data = user_data;
    return 0;
}

int cloud_stream_mgr_init(void)
{
    if (!s_cloud_ops) {
        LISA_LOGW(TAG, "cloud stream ops not registered");
        return -1;
    }
    notify_state(CLOUD_STREAM_STATE_IDLE);
    if (!s_cloud_ops->init) {
        return 0;
    }
    return s_cloud_ops->init();
}

enum cloud_stream_state cloud_stream_mgr_get_state(void)
{
    return s_state;
}

int cloud_stream_mgr_is_streaming(void)
{
    return s_state == CLOUD_STREAM_STATE_STREAMING;
}

int cloud_stream_mgr_connect(void)
{
    if (!s_cloud_ops || !s_cloud_ops->connect) {
        return -1;
    }
    LISA_LOGI(TAG, "connecting to cloud");
    notify_state(CLOUD_STREAM_STATE_CONNECTING);
    int ret = s_cloud_ops->connect();
    if (ret == 0) {
        notify_state(CLOUD_STREAM_STATE_STREAMING);
    } else {
        notify_state(CLOUD_STREAM_STATE_ERROR);
    }
    return ret;
}

int cloud_stream_mgr_send_frame(const uint8_t *data, uint32_t size,
                                uint32_t width, uint32_t height, uint32_t format)
{
    if (!s_cloud_ops || !s_cloud_ops->send_frame) {
        return -1;
    }
    return s_cloud_ops->send_frame(data, size, width, height, format);
}

int cloud_stream_mgr_disconnect(void)
{
    if (!s_cloud_ops || !s_cloud_ops->disconnect) {
        return -1;
    }
    LISA_LOGI(TAG, "disconnecting from cloud");
    int ret = s_cloud_ops->disconnect();
    notify_state(CLOUD_STREAM_STATE_IDLE);
    return ret;
}

void cloud_stream_mgr_deinit(void)
{
    if (s_cloud_ops && s_cloud_ops->deinit) {
        s_cloud_ops->deinit();
    }
    notify_state(CLOUD_STREAM_STATE_IDLE);
    s_state_cb = NULL;
    s_state_cb_user_data = NULL;
}
