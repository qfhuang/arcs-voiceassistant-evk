/**
 * @file sleep_manager.c
 * @brief Simplified sleep mode management implementation
 * @copyright Copyright (C) 2025 ANHUI LISTENAI Co., Ltd. All Rights Reserved.
 */

#include "sleep_manager.h"
#include "IOMuxManager.h"
#include "lisa_log.h"

#include <stddef.h>

#define TAG "sleep_mgr"

#define PMU_WAKEUP_FUN_SEL 1

int sleep_enable_wakeup_gpio(pmu_wakeupsrc_t src, uint8_t polarity)
{
    if (src < PMU_WAKEUP_GPIOB_00 || src > PMU_WAKEUP_GPIOB_09) {
        LISA_LOGE(TAG, "invalid gpio wakeup src: %d", src);
        return -1;
    }

    uint8_t pin = src - PMU_WAKEUP_GPIOB_00;

    HAL_PMU_GPIOPolaritySelect((pmu_gpio_src_t)src, polarity);
    HAL_PMU_EnableWakeUpSrc(src);
    AON_IOMuxManager_PinConfigure(CSK_IOMUX_PAD_B, pin, PMU_WAKEUP_FUN_SEL);

    LISA_LOGI(TAG, "gpio wakeup enabled: GPIOB_%02d, polarity=%d", pin, polarity);
    return 0;
}

int sleep_enable_wakeup_src(pmu_wakeupsrc_t src)
{
    if (src == PMU_WAKEUP_NONE) {
        LISA_LOGE(TAG, "invalid wakeup src: NONE");
        return -1;
    }

    HAL_PMU_EnableWakeUpSrc(src);
    return 0;
}

int sleep_disable_wakeup_src(pmu_wakeupsrc_t src)
{
    if (src == PMU_WAKEUP_NONE) {
        LISA_LOGE(TAG, "invalid wakeup src: NONE");
        return -1;
    }

    HAL_PMU_DisableWakeUpSrc(src);
    return 0;
}

void sleep_disable_all_wakeup_srcs(void)
{
    static const pmu_wakeupsrc_t aon_wakeup_srcs[] = {
        PMU_WAKEUP_TIMER,
        PMU_WAKEUP_IWDT,
        PMU_WAKEUP_KEY0,
        PMU_WAKEUP_KEY1,
        PMU_WAKEUP_RTC,
        PMU_WAKEUP_BT,
        PMU_WAKEUP_WIFI,
    };

    for (size_t i = 0; i < sizeof(aon_wakeup_srcs) / sizeof(aon_wakeup_srcs[0]); i++) {
        HAL_PMU_DisableWakeUpSrc(aon_wakeup_srcs[i]);
    }

    for (pmu_wakeupsrc_t src = PMU_WAKEUP_GPIOB_00; src <= PMU_WAKEUP_GPIOB_09; src++) {
        HAL_PMU_DisableWakeUpSrc(src);
    }
}

int sleep_enter(const sleep_config_t *config)
{
    sleep_config_t cfg = config ? *config : (sleep_config_t)SLEEP_CONFIG_DEFAULT();

    HAL_PMU_PreConfigSleepTrigger(cfg.trigger);

    switch (cfg.mode) {
    case PMU_SLEEPMODE_MODE1:
        break;
    case PMU_SLEEPMODE_MODE2:
    case PMU_SLEEPMODE_MODE3:
        if (cfg.disable_rc32k) {
            __HAL_PMU_RC32K_DISABLE();
        }
        if (cfg.disable_xo24m) {
            __HAL_PMU_XO24M_DISABLE();
        }
        break;
    }

    LISA_LOGI(TAG, "entering sleep mode %d", cfg.mode);

    HAL_PMU_EnterDeepSleepMode(cfg.mode, cfg.entry);

    LISA_LOGE(TAG, "sleep entry failed");
    return -1;
}

pmu_wakeupsrc_t sleep_get_wakeup_cause(void)
{
    return HAL_PMU_GetWakeUpCause();
}

void sleep_clear_wakeup_cause(void)
{
    HAL_PMU_ClearWakeUpCause();
}
