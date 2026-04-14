/**
 * @file door_lock_event.h
 * @brief 智能门锁事件定义
 *
 * 定义门锁业务相关的标准事件，基于 pdk_msg 框架。
 * MCU 通信层或其他触发源只需发布对应事件，业务层统一处理。
 */

#ifndef __DOOR_LOCK_EVENT_H__
#define __DOOR_LOCK_EVENT_H__

#include <stdint.h>
#include "pdk_msg.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 门锁事件定义（使用 PDK_DOMAIN_APPLICATION 域）
 */
enum {
    /* 触发类事件：由外部（MCU/按键等）触发 */
    DOOR_LOCK_EVT_FACE_DETECT = PDK_MSG_ID(PDK_DOMAIN_APPLICATION, 0x100),
    DOOR_LOCK_EVT_DISPLAY,
    DOOR_LOCK_EVT_CLOUD_STREAM,
    DOOR_LOCK_EVT_RTSP_STREAM,

    /* 停止类事件 */
    DOOR_LOCK_EVT_STOP_FACE_DETECT,
    DOOR_LOCK_EVT_STOP_DISPLAY,
    DOOR_LOCK_EVT_STOP_CLOUD_STREAM,
    DOOR_LOCK_EVT_STOP_RTSP_STREAM,

    /* 结果类事件：由内部模块产生 */
    DOOR_LOCK_EVT_FACE_RESULT,
    DOOR_LOCK_EVT_LIVENESS_RESULT,

    DOOR_LOCK_EVT_MAX,
};

/**
 * @brief 人脸检测结果
 */
struct door_lock_face_result {
    int detected;       /**< 是否检测到人脸 */
    int confidence;     /**< 置信度 (0-100) */
    int face_id;        /**< 人脸 ID（已注册返回 ID，未注册返回 -1） */
};

/**
 * @brief 活体检测结果
 */
struct door_lock_liveness_result {
    int is_live;        /**< 是否为活体 */
    int confidence;     /**< 置信度 (0-100) */
};

/**
 * @brief 发布门锁事件
 *
 * @param event 事件 ID（DOOR_LOCK_EVT_xxx）
 * @param data 事件数据（可为 NULL）
 * @param len 数据长度
 * @return 0 成功，负值失败
 */
int door_lock_event_publish(uint32_t event, void *data, uint32_t len);

/**
 * @brief 初始化门锁事件模块
 *
 * @return 0 成功，负值失败
 */
int door_lock_event_init(void);

#ifdef __cplusplus
}
#endif

#endif /* __DOOR_LOCK_EVENT_H__ */
