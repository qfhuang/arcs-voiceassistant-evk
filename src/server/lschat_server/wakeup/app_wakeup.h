#pragma once

#include <stdint.h>

struct wakeup_algo_res {
    uint8_t *addr;
    uint32_t size;
};

struct wakeup_algo_resources {
    struct wakeup_algo_res mlp;
    struct wakeup_algo_res wrap;
};

typedef enum{
    APP_WAKEUP_SENSITIVITY_LEVEL_0 = 0, /*极易唤醒*/
    APP_WAKEUP_SENSITIVITY_LEVEL_1,     /*易唤醒*/
    APP_WAKEUP_SENSITIVITY_LEVEL_2,      /*默认档位*/
    APP_WAKEUP_SENSITIVITY_LEVEL_3,      /*难唤醒*/
    APP_WAKEUP_SENSITIVITY_LEVEL_4,      /*极难唤醒*/
}app_wakeup_sensitivity_level_e;

int app_wakeup_init(struct wakeup_algo_resources *res);

/**
 * @brief 降噪后音频输出回调类型
 * @param data 音频数据地址
 * @param len 数据字节数
 */
typedef void (*app_wakeup_audio_out_cb_t)(const void *data, int len);

/**
 * @brief 音频输出回调节点（调用者分配，生命周期由调用者管理）
 */
struct app_wakeup_audio_out_node {
    struct app_wakeup_audio_out_node *next;
    app_wakeup_audio_out_cb_t cb;
};

/**
 * @brief 注册降噪后音频输出回调（链表，无数量限制）
 * @param entry 回调节点，调用者分配并保持有效
 * @return 0 成功，-1 参数无效
 */
int app_wakeup_audio_out_cb_register(struct app_wakeup_audio_out_node *entry);

/**
 * @brief 注销降噪后音频输出回调
 * @param entry 要注销的回调节点
 * @return 0 成功，-1 未找到
 */
int app_wakeup_audio_out_cb_unregister(struct app_wakeup_audio_out_node *entry);

/**
 * @brief 设置唤醒灵敏度级别
 * @param level 灵敏度级别: LEVEL_0(低), LEVEL_1(中), LEVEL_2(高)
 * @return 0: 成功, 其他值: 失败
 */
int app_wakeup_sensitivity_level_set(app_wakeup_sensitivity_level_e level);

/**
 * @brief 获取当前唤醒灵敏度级别
 * @return 当前灵敏度级别
 */
app_wakeup_sensitivity_level_e app_wakeup_sensitivity_level_get(void);