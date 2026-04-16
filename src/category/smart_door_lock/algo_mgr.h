/**
 * @file algo_mgr.h
 * @brief 算法管理抽象层
 *
 * 提供人脸检测和活体检测的统一接口。
 * 具体算法实现通过 ops 注册，支持对接不同的算法平台。
 */

#ifndef __ALGO_MGR_H__
#define __ALGO_MGR_H__

#include <stdint.h>
#include "door_lock_event.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 算法操作接口
 *
 * 具体算法平台需实现此接口并通过 algo_mgr_register 注册。
 */
struct algo_ops {
    /**
     * @brief 算法初始化
     * @return 0 成功，负值失败
     */
    int (*init)(void);

    /**
     * @brief 人脸检测
     * @param frame_data 帧数据
     * @param frame_size 帧大小
     * @param width 帧宽度
     * @param height 帧高度
     * @param result 输出检测结果
     * @return 0 成功，负值失败
     */
    int (*face_detect)(const uint8_t *frame_data, uint32_t frame_size,
                       uint32_t width, uint32_t height,
                       struct door_lock_face_result *result);

    /**
     * @brief 活体检测
     * @param frame_data 帧数据
     * @param frame_size 帧大小
     * @param width 帧宽度
     * @param height 帧高度
     * @param result 输出检测结果
     * @return 0 成功，负值失败
     */
    int (*liveness_detect)(const uint8_t *frame_data, uint32_t frame_size,
                           uint32_t width, uint32_t height,
                           struct door_lock_liveness_result *result);

    /**
     * @brief 算法反初始化
     */
    void (*deinit)(void);
};

/**
 * @brief 注册算法操作接口
 *
 * @param ops 操作接口指针（生命周期由调用者保证）
 * @return 0 成功，负值失败
 */
int algo_mgr_register(const struct algo_ops *ops);

/**
 * @brief 初始化算法模块
 * @return 0 成功，负值失败
 */
int algo_mgr_init(void);

/**
 * @brief 执行人脸检测
 * @param frame_data 帧数据
 * @param frame_size 帧大小
 * @param width 帧宽度
 * @param height 帧高度
 * @param result 输出检测结果
 * @return 0 成功，负值失败
 */
int algo_mgr_face_detect(const uint8_t *frame_data, uint32_t frame_size,
                         uint32_t width, uint32_t height,
                         struct door_lock_face_result *result);

/**
 * @brief 执行活体检测
 * @param frame_data 帧数据
 * @param frame_size 帧大小
 * @param width 帧宽度
 * @param height 帧高度
 * @param result 输出检测结果
 * @return 0 成功，负值失败
 */
int algo_mgr_liveness_detect(const uint8_t *frame_data, uint32_t frame_size,
                             uint32_t width, uint32_t height,
                             struct door_lock_liveness_result *result);

/**
 * @brief 反初始化算法模块
 */
void algo_mgr_deinit(void);

#ifdef __cplusplus
}
#endif

#endif /* __ALGO_MGR_H__ */
