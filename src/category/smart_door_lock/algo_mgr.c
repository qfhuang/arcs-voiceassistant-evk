/**
 * @file algo_mgr.c
 * @brief 算法管理抽象层实现
 */

#include "algo_mgr.h"

#define TAG "algo_mgr"
#include "lisa_log.h"

static const struct algo_ops *s_algo_ops;

int algo_mgr_register(const struct algo_ops *ops)
{
    if (!ops) {
        return -1;
    }
    LISA_LOGI(TAG, "register algo ops");
    s_algo_ops = ops;
    return 0;
}

int algo_mgr_init(void)
{
    if (!s_algo_ops) {
        LISA_LOGW(TAG, "algo ops not registered");
        return -1;
    }
    if (!s_algo_ops->init) {
        return 0;
    }
    return s_algo_ops->init();
}

int algo_mgr_face_detect(const uint8_t *frame_data, uint32_t frame_size,
                         uint32_t width, uint32_t height,
                         struct door_lock_face_result *result)
{
    if (!s_algo_ops || !s_algo_ops->face_detect) {
        LISA_LOGW(TAG, "face_detect not implemented");
        return -1;
    }
    return s_algo_ops->face_detect(frame_data, frame_size, width, height, result);
}

int algo_mgr_liveness_detect(const uint8_t *frame_data, uint32_t frame_size,
                             uint32_t width, uint32_t height,
                             struct door_lock_liveness_result *result)
{
    if (!s_algo_ops || !s_algo_ops->liveness_detect) {
        LISA_LOGW(TAG, "liveness_detect not implemented");
        return -1;
    }
    return s_algo_ops->liveness_detect(frame_data, frame_size, width, height, result);
}

void algo_mgr_deinit(void)
{
    if (s_algo_ops && s_algo_ops->deinit) {
        s_algo_ops->deinit();
    }
}
