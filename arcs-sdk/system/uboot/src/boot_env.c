/*
 * Boot环境管理
 * 
 * 使用 boot control store 后端存储启动配置：启动模式、活动槽位、更新状态等
 */

#include "boot_env.h"
#include "boot_ota_request.h"
#include "syslog.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>

#ifdef CONFIG_BOOT_CONTROL_STORE_EASYFLASH
#include "easyflash.h"
#endif

/* 最大重试次数 */
#define BOOT_MAX_RETRY  3

#ifndef CONFIG_BOOT_CONTROL_STORE_EASYFLASH
static boot_slot_t g_boot_active_slot = BOOT_SLOT_A;
#endif

/*
 * 初始化启动环境
 */
int boot_env_init(uint32_t store_base)
{
#ifdef CONFIG_BOOT_CONTROL_STORE_EASYFLASH
    EfErrCode err;
    
    printk("boot_env: init control store at 0x%08x\n", store_base);
    
    /* 初始化EasyFlash，无默认环境变量 */
    err = ef_env_init(NULL, 0, store_base);
    if (err != EF_NO_ERR) {
        printk("boot_env: ef_env_init failed %d\n", err);
        return -1;
    }
    
    return 0;
#else
    (void)store_base;
    return 0;
#endif
}

/*
 * 获取启动模式
 */
boot_mode_t boot_env_get_mode(void)
{
    return boot_ota_request_get_mode();
}

bool boot_env_is_update_mode(void)
{
    return boot_env_get_mode() != BOOT_MODE_NORMAL;
}

/*
 * 设置启动模式
 */
int boot_env_set_mode(boot_mode_t mode)
{
    return boot_ota_request_set_mode(mode);
}

int boot_env_enter_update_mode(void)
{
    return boot_env_set_mode(BOOT_MODE_UPDATE);
}

int boot_env_enter_normal_mode(void)
{
    return boot_env_set_mode(BOOT_MODE_NORMAL);
}

/*
 * 获取当前活动槽位
 */
boot_slot_t boot_env_get_active_slot(void)
{
#ifdef CONFIG_BOOT_CONTROL_STORE_EASYFLASH
    char *val = ef_get_env(BOOT_ENV_KEY_ACTIVE);
    
    if (val == NULL || strcmp(val, BOOT_SLOT_VAL_A) == 0) {
        return BOOT_SLOT_A;
    } else if (strcmp(val, BOOT_SLOT_VAL_B) == 0) {
        return BOOT_SLOT_B;
    }
    
    return BOOT_SLOT_A;
#else
    return g_boot_active_slot;
#endif
}

/*
 * 设置当前活动槽位
 */
int boot_env_set_active_slot(boot_slot_t slot)
{
#ifdef CONFIG_BOOT_CONTROL_STORE_EASYFLASH
    const char *val = (slot == BOOT_SLOT_B) ? BOOT_SLOT_VAL_B : BOOT_SLOT_VAL_A;
    
    if (ef_set_and_save_env(BOOT_ENV_KEY_ACTIVE, val) != EF_NO_ERR) {
        return -1;
    }
    
    printk("boot_env: active slot set to %s\n", val);
    return 0;
#else
    g_boot_active_slot = slot;
    return 0;
#endif
}
