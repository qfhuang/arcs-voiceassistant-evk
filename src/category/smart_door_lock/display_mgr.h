/**
 * @file display_mgr.h
 * @brief 显示管理抽象层
 *
 * 提供摄像头帧数据上屏的统一接口。
 * 具体显示实现通过 ops 注册，支持对接不同的显示硬件。
 */

#ifndef __DISPLAY_MGR_H__
#define __DISPLAY_MGR_H__

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 显示操作接口
 */
struct display_ops {
    /**
     * @brief 显示初始化
     * @return 0 成功，负值失败
     */
    int (*init)(void);

    /**
     * @brief 送帧数据到显示设备
     * @param data 帧数据
     * @param size 帧大小
     * @param width 帧宽度
     * @param height 帧高度
     * @param format 像素格式
     * @return 0 成功，负值失败
     */
    int (*show_frame)(const uint8_t *data, uint32_t size,
                      uint32_t width, uint32_t height, uint32_t format);

    /**
     * @brief 清屏
     * @return 0 成功，负值失败
     */
    int (*clear)(void);

    /**
     * @brief 显示反初始化
     */
    void (*deinit)(void);
};

/**
 * @brief 注册显示操作接口
 *
 * @param ops 操作接口指针（生命周期由调用者保证）
 * @return 0 成功，负值失败
 */
int display_mgr_register(const struct display_ops *ops);

/**
 * @brief 初始化显示模块
 * @return 0 成功，负值失败
 */
int display_mgr_init(void);

/**
 * @brief 送帧数据上屏
 * @param data 帧数据
 * @param size 帧大小
 * @param width 帧宽度
 * @param height 帧高度
 * @param format 像素格式
 * @return 0 成功，负值失败
 */
int display_mgr_show_frame(const uint8_t *data, uint32_t size,
                           uint32_t width, uint32_t height, uint32_t format);

/**
 * @brief 清屏
 * @return 0 成功，负值失败
 */
int display_mgr_clear(void);

/**
 * @brief 反初始化显示模块
 */
void display_mgr_deinit(void);

#ifdef __cplusplus
}
#endif

#endif /* __DISPLAY_MGR_H__ */
