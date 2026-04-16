/**
 * @file smart_door_lock_init.c
 * @brief 智能门锁品类初始化
 *
 * 初始化门锁框架各模块（事件、核心调度）。
 * 具体硬件 ops 由 app 层注册，此处只做框架初始化。
 */

#include <stddef.h>
#include "door_lock_event.h"
#include "door_lock_core.h"

#define TAG "smart_door_lock"
#include "lisa_log.h"

void smart_door_lock_category_init(void)
{
    LISA_LOGI(TAG, "smart door lock category init");

    /* 初始化事件模块 */
    door_lock_event_init();

    /* 初始化核心调度（需在 app 层注册完 ops 之后调用） */
    door_lock_core_init();
}
