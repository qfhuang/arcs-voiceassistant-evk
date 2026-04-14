/**
 * @file camera_mgr.h
 * @brief 摄像头管理抽象层
 *
 * 支持 IR（红外）和 RGB 两路摄像头的统一管理。
 * 具体硬件实现通过 ops 注册，框架层只调用抽象接口。
 */

#ifndef __CAMERA_MGR_H__
#define __CAMERA_MGR_H__

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 摄像头类型
 */
enum camera_type {
    CAMERA_TYPE_IR = 0,     /**< 红外摄像头（用于人脸/活体检测） */
    CAMERA_TYPE_RGB,        /**< RGB摄像头（用于显示/推流） */
    CAMERA_TYPE_MAX,
};

/**
 * @brief 帧数据描述
 */
struct camera_frame {
    uint8_t *data;          /**< 帧数据指针 */
    uint32_t size;          /**< 帧数据大小 */
    uint32_t width;         /**< 帧宽度 */
    uint32_t height;        /**< 帧高度 */
    uint32_t format;        /**< 像素格式（由具体实现定义） */
};

/**
 * @brief 帧回调函数类型
 *
 * 当新帧到达时被调用，用于持续流式获取帧数据。
 *
 * @param type 摄像头类型
 * @param frame 帧数据描述
 * @param user_data 用户自定义数据
 */
typedef void (*camera_frame_cb_t)(enum camera_type type,
                                  const struct camera_frame *frame,
                                  void *user_data);

/**
 * @brief 摄像头操作接口
 *
 * 具体硬件平台需实现此接口并通过 camera_mgr_register 注册。
 */
struct camera_ops {
    int (*init)(void);
    int (*start)(void);
    int (*stop)(void);
    int (*get_frame)(struct camera_frame *frame, uint32_t timeout_ms);
    int (*release_frame)(struct camera_frame *frame);
    void (*deinit)(void);
};

/**
 * @brief 注册摄像头操作接口
 *
 * @param type 摄像头类型
 * @param ops 操作接口指针（生命周期由调用者保证）
 * @return 0 成功，负值失败
 */
int camera_mgr_register(enum camera_type type, const struct camera_ops *ops);

/**
 * @brief 初始化指定摄像头
 *
 * @param type 摄像头类型
 * @return 0 成功，负值失败
 */
int camera_mgr_init(enum camera_type type);

/**
 * @brief 启动指定摄像头采集
 *
 * @param type 摄像头类型
 * @return 0 成功，负值失败
 */
int camera_mgr_start(enum camera_type type);

/**
 * @brief 停止指定摄像头采集
 *
 * @param type 摄像头类型
 * @return 0 成功，负值失败
 */
int camera_mgr_stop(enum camera_type type);

/**
 * @brief 获取一帧数据（同步阻塞）
 *
 * @param type 摄像头类型
 * @param frame 输出帧数据
 * @param timeout_ms 超时时间（毫秒）
 * @return 0 成功，负值失败
 */
int camera_mgr_get_frame(enum camera_type type, struct camera_frame *frame,
                         uint32_t timeout_ms);

/**
 * @brief 释放帧数据
 *
 * @param type 摄像头类型
 * @param frame 要释放的帧
 * @return 0 成功，负值失败
 */
int camera_mgr_release_frame(enum camera_type type, struct camera_frame *frame);

/**
 * @brief 反初始化指定摄像头
 *
 * @param type 摄像头类型
 */
void camera_mgr_deinit(enum camera_type type);

#ifdef __cplusplus
}
#endif

#endif /* __CAMERA_MGR_H__ */
