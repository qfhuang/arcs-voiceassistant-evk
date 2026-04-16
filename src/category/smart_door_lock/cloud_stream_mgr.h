/**
 * @file cloud_stream_mgr.h
 * @brief 云端推流管理抽象层
 *
 * 提供摄像头帧数据推送到云端平台的统一接口。
 * 具体云端平台实现通过 ops 注册，支持对接不同的云端服务。
 */

#ifndef __CLOUD_STREAM_MGR_H__
#define __CLOUD_STREAM_MGR_H__

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 云端推流状态
 */
enum cloud_stream_state {
    CLOUD_STREAM_STATE_IDLE = 0,
    CLOUD_STREAM_STATE_CONNECTING,
    CLOUD_STREAM_STATE_STREAMING,
    CLOUD_STREAM_STATE_ERROR,
};

/**
 * @brief 云端推流状态回调
 *
 * @param state 当前状态
 * @param user_data 用户自定义数据
 */
typedef void (*cloud_stream_state_cb_t)(enum cloud_stream_state state, void *user_data);

/**
 * @brief 云端推流操作接口
 */
struct cloud_stream_ops {
    /**
     * @brief 初始化云端推流
     * @return 0 成功，负值失败
     */
    int (*init)(void);

    /**
     * @brief 连接云端平台
     * @return 0 成功，负值失败
     */
    int (*connect)(void);

    /**
     * @brief 发送一帧数据到云端
     * @param data 帧数据
     * @param size 帧大小
     * @param width 帧宽度
     * @param height 帧高度
     * @param format 像素格式
     * @return 0 成功，负值失败
     */
    int (*send_frame)(const uint8_t *data, uint32_t size,
                      uint32_t width, uint32_t height, uint32_t format);

    /**
     * @brief 断开云端连接
     * @return 0 成功，负值失败
     */
    int (*disconnect)(void);

    /**
     * @brief 反初始化
     */
    void (*deinit)(void);
};

/**
 * @brief 注册云端推流操作接口
 *
 * @param ops 操作接口指针（生命周期由调用者保证）
 * @return 0 成功，负值失败
 */
int cloud_stream_mgr_register(const struct cloud_stream_ops *ops);

/**
 * @brief 设置状态回调
 *
 * @param cb 回调函数
 * @param user_data 用户自定义数据
 * @return 0 成功，负值失败
 */
int cloud_stream_mgr_set_state_cb(cloud_stream_state_cb_t cb, void *user_data);

/**
 * @brief 初始化云端推流模块
 * @return 0 成功，负值失败
 */
int cloud_stream_mgr_init(void);

/**
 * @brief 获取当前推流状态
 * @return 当前状态
 */
enum cloud_stream_state cloud_stream_mgr_get_state(void);

/**
 * @brief 是否处于推流状态
 * @return 1 表示正在推流，0 表示非推流状态
 */
int cloud_stream_mgr_is_streaming(void);

/**
 * @brief 连接云端平台
 * @return 0 成功，负值失败
 */
int cloud_stream_mgr_connect(void);

/**
 * @brief 发送一帧数据到云端
 * @param data 帧数据
 * @param size 帧大小
 * @param width 帧宽度
 * @param height 帧高度
 * @param format 像素格式
 * @return 0 成功，负值失败
 */
int cloud_stream_mgr_send_frame(const uint8_t *data, uint32_t size,
                                uint32_t width, uint32_t height, uint32_t format);

/**
 * @brief 断开云端连接
 * @return 0 成功，负值失败
 */
int cloud_stream_mgr_disconnect(void);

/**
 * @brief 反初始化云端推流模块
 */
void cloud_stream_mgr_deinit(void);

#ifdef __cplusplus
}
#endif

#endif /* __CLOUD_STREAM_MGR_H__ */
