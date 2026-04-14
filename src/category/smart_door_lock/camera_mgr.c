/**
 * @file camera_mgr.c
 * @brief 摄像头管理抽象层实现
 */

#include "camera_mgr.h"
#include <string.h>

#define TAG "camera_mgr"
#include "lisa_log.h"

static const struct camera_ops *s_camera_ops[CAMERA_TYPE_MAX];

static const char *camera_type_str(enum camera_type type)
{
    switch (type) {
    case CAMERA_TYPE_IR:  return "IR";
    case CAMERA_TYPE_RGB: return "RGB";
    default:              return "UNKNOWN";
    }
}

int camera_mgr_register(enum camera_type type, const struct camera_ops *ops)
{
    if (type >= CAMERA_TYPE_MAX || !ops) {
        return -1;
    }
    LISA_LOGI(TAG, "register %s camera ops", camera_type_str(type));
    s_camera_ops[type] = ops;
    return 0;
}

int camera_mgr_init(enum camera_type type)
{
    if (type >= CAMERA_TYPE_MAX || !s_camera_ops[type]) {
        LISA_LOGW(TAG, "%s camera not registered", camera_type_str(type));
        return -1;
    }
    if (!s_camera_ops[type]->init) {
        return 0;
    }
    return s_camera_ops[type]->init();
}

int camera_mgr_start(enum camera_type type)
{
    if (type >= CAMERA_TYPE_MAX || !s_camera_ops[type]) {
        return -1;
    }
    if (!s_camera_ops[type]->start) {
        return 0;
    }
    LISA_LOGI(TAG, "start %s camera", camera_type_str(type));
    return s_camera_ops[type]->start();
}

int camera_mgr_stop(enum camera_type type)
{
    if (type >= CAMERA_TYPE_MAX || !s_camera_ops[type]) {
        return -1;
    }
    if (!s_camera_ops[type]->stop) {
        return 0;
    }
    LISA_LOGI(TAG, "stop %s camera", camera_type_str(type));
    return s_camera_ops[type]->stop();
}

int camera_mgr_get_frame(enum camera_type type, struct camera_frame *frame,
                         uint32_t timeout_ms)
{
    if (type >= CAMERA_TYPE_MAX || !s_camera_ops[type] || !frame) {
        return -1;
    }
    if (!s_camera_ops[type]->get_frame) {
        return -1;
    }
    return s_camera_ops[type]->get_frame(frame, timeout_ms);
}

int camera_mgr_release_frame(enum camera_type type, struct camera_frame *frame)
{
    if (type >= CAMERA_TYPE_MAX || !s_camera_ops[type] || !frame) {
        return -1;
    }
    if (!s_camera_ops[type]->release_frame) {
        return 0;
    }
    return s_camera_ops[type]->release_frame(frame);
}

void camera_mgr_deinit(enum camera_type type)
{
    if (type >= CAMERA_TYPE_MAX || !s_camera_ops[type]) {
        return;
    }
    if (s_camera_ops[type]->deinit) {
        s_camera_ops[type]->deinit();
    }
}
