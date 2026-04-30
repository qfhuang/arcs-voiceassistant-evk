/**
 * @file sleep_manager.h
 * @brief Simplified sleep mode management API
 * @copyright Copyright (C) 2025 ANHUI LISTENAI Co., Ltd. All Rights Reserved.
 */

#ifndef __SLEEP_MANAGER_H__
#define __SLEEP_MANAGER_H__

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>
#include "PowerManager.h"

/**
 * @brief 睡眠配置
 */
typedef struct {
    pmu_sleepmode_t mode;          /**< 睡眠模式: MODE1/MODE2/MODE3 */
    pmu_sleep_trigger_t trigger;   /**< 触发方式: CP/AP/BOTH */
    uint8_t entry;                 /**< 进入方式: WFI 或 WFE */
    bool disable_rc32k;            /**< 是否关闭 RC32K 晶振 */
    bool disable_xo24m;            /**< 是否关闭 24MHz 晶振（MODE2/3 有效） */
} sleep_config_t;

/** 默认配置: MODE3, CP 触发, WFI, 保留 XO24M */
#define SLEEP_CONFIG_DEFAULT()                                                                                         \
    {                                                                                                                  \
        .mode = PMU_SLEEPMODE_MODE3,                                                                                   \
        .trigger = PMU_SLEEP_CMD_BY_CP,                                                                                \
        .entry = PMU_DEEPSLEEPENTRY_WFI,                                                                               \
        .disable_rc32k = false,                                                                                        \
        .disable_xo24m = false,                                                                                        \
    }

/**
 * @brief 配置 GPIO 唤醒源
 *
 * 一次调用完成极性设置、唤醒源使能和 IOMUX 配置。
 * 需在 sleep_enter() 之前调用。
 *
 * @param src       PMU_WAKEUP_GPIOB_xx
 * @param polarity  0 = 高电平唤醒, 1 = 低电平唤醒
 * @return 0 成功, -1 参数无效
 */
int sleep_enable_wakeup_gpio(pmu_wakeupsrc_t src, uint8_t polarity);

/**
 * @brief 使能非 GPIO 唤醒源
 *
 * @param src  PMU_WAKEUP_TIMER / _RTC / _KEY0 / _KEY1 等
 * @return 0 成功, -1 参数无效
 */
int sleep_enable_wakeup_src(pmu_wakeupsrc_t src);

/**
 * @brief 禁用唤醒源
 */
int sleep_disable_wakeup_src(pmu_wakeupsrc_t src);

/**
 * @brief 禁用全部 PMU 唤醒源
 */
void sleep_disable_all_wakeup_srcs(void);

/**
 * @brief 进入睡眠模式
 *
 * 自动处理时钟管理和触发配置，成功后不会返回。
 * mode2: rc32=enable xo24m=disable ~10uA
 *        rc32=enable xo24m=enable  ~60-70uA
 *
 * @param config 睡眠配置，传 NULL 使用默认配置
 * @return -1 表示进入睡眠失败（正常不应返回）
 */
int sleep_enter(const sleep_config_t *config);

/**
 * @brief 获取上次唤醒原因
 *
 * @return 唤醒源，或 PMU_WAKEUP_NONE
 */
pmu_wakeupsrc_t sleep_get_wakeup_cause(void);

/**
 * @brief 清除唤醒原因寄存器
 */
void sleep_clear_wakeup_cause(void);

#ifdef __cplusplus
}
#endif

#endif /* __SLEEP_MANAGER_H__ */
