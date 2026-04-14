# sunra-e-bike 语音交互工程实现计划

> **For Claude:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task.

**Goal:** 创建基于 ARCS 双核架构的二轮车语音交互工程，通过 cAT 框架在 UART 上提供 AT 命令接口。

**Architecture:** CP 端基于 aopu-yuba 裁剪，去掉家电控制/雷达/传感器，新增 cAT AT 命令层。AP 端复用 remote-ap（构建时传入单麦配置）。两路 UART（uart2/uart3）各运行一个 cAT 实例。ebus 消息桥接 AT 层和平台服务。

**Tech Stack:** C (C99), ARCS SDK, cAT AT parser, FreeRTOS, ebus (voice_msg), LSChat cloud

**Design Doc:** `docs/plans/2026-03-05-sunra-ebike-design.md`

---

## Task 1: 创建工程骨架 — 构建系统

**Files:**
- Create: `apps/sunra-e-bike/CMakeLists.txt`
- Create: `apps/sunra-e-bike/Kconfig`
- Create: `apps/sunra-e-bike/version`
- Create: `apps/sunra-e-bike/version.cmake`
- Create: `apps/sunra-e-bike/version.h.in`
- Copy: `apps/sunra-e-bike/memap.h` (from `apps/aopu-yuba/memap.h`)

**Step 1: 创建 CMakeLists.txt**

```cmake
cmake_minimum_required(VERSION 3.13)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT DEFINED BOARD)
    set(BOARD "aopu-yuba")
    message(STATUS "Using default BOARD: ${BOARD}")
endif()

find_package(listenai-cmake REQUIRED HINTS $ENV{ARCS_BASE})

project(sunra-e-bike)

include(version.cmake)

add_definitions(-DLISTEN_CLOUD -DCONFIG_EXT_RAM)

listenai_include_directories(${CMAKE_CURRENT_SOURCE_DIR})

get_filename_component(PROJECT_TOP_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../.. ABSOLUTE)
message(STATUS "PROJECT_TOP_DIR: ${PROJECT_TOP_DIR}")
add_subdirectory(${PROJECT_TOP_DIR}/modules ${CMAKE_BINARY_DIR}/modules)
add_subdirectory(${PROJECT_TOP_DIR}/src ${CMAKE_BINARY_DIR}/src)

listenai_add_executable(${PROJECT_NAME})

add_subdirectory(at_service)

target_sources(
    ${PROJECT_NAME} PRIVATE
    main.c
)

target_link_options(${PROJECT_NAME} PRIVATE
    -Wl,--wrap,gettimeofday
    -Wl,--wrap,settimeofday
    -Wl,--wrap,time
    -Wl,--wrap,gmtime_r
)
```

**Step 2: 创建 Kconfig**

```kconfig
config APP_SUNRA_EBIKE
    bool
    default y
    select CATEGORY_EBIKE

# Include ARCS SDK modules (mandatory)
rsource "$LISTENAI_MODULES"

# Include project modules and src
orsource "../../modules/Kconfig"
orsource "../../src/Kconfig"
```

**Step 3: 创建 version 文件**

`version`:
```
major: 1
minor: 0
build: 0
```

`version.cmake` (复制 `apps/aopu-yuba/version.cmake` 不变):
参考 aopu-yuba/version.cmake 的内容完整复制。

`version.h.in` (复制 `apps/aopu-yuba/version.h.in` 不变):
参考 aopu-yuba/version.h.in 的内容完整复制。

**Step 4: 复制 memap.h**

从 `apps/aopu-yuba/memap.h` 原样复制到 `apps/sunra-e-bike/memap.h`。

**Step 5: 验证**

Run: `ls apps/sunra-e-bike/`
Expected: CMakeLists.txt, Kconfig, version, version.cmake, version.h.in, memap.h

---

## Task 2: 创建 prj.conf

**Files:**
- Create: `apps/sunra-e-bike/prj.conf`

**Step 1: 创建 prj.conf**

基于 aopu-yuba 的 prj.conf 裁剪，关键变更：
- `CATEGORY_YUBA` → `CATEGORY_EBIKE`
- 去掉显示、触摸、摄像头、LVGL
- 改为单麦算法 (`ALGORITHM_TYPE_SINGLE_MIC`)
- 增加 cAT 模块配置
- 增加 uart3
- 去掉 `FLEXIBLE_BUTTON`, `BATTERY_COLLECTION`
- 更新云端 Product ID/Secret（占位值，后续填入实际值）

```kconfig
# 项目可根据需要在此文件中设置对应的配置
CONFIG_ARCS_HAL_WARNING_DISABLE=y
CONFIG_SDK_MODULE_EASYLOGGER=y
CONFIG_EASYLOGGER_LINE_BUF_SIZE=4096
CONFIG_BOOT_HART=n

CONFIG_MODULE_FREERTOS=y
CONFIG_MODULE_HEAP=y
CONFIG_LINK_OPTION_NOSYS_SPECS=y
CONFIG_FREERTOS_STATIC_ALLOCATION_ENABLE=y

CONFIG_ARCS_CP_CORE=y

# mbedTLS
CONFIG_SDK_MODULE_MBEDTLS=y
CONFIG_CUSTOM_MBEDTLS_CFG_FILE=y
CONFIG_MBEDTLS_CFG_FILE="app-config-tls-generic.h"
CONFIG_MBEDTLS_HARDWARE_ENTROPY=y
CONFIG_MBEDTLS_HAVE_ASM=y
CONFIG_MBEDTLS_HAVE_TIME_DATE=y
CONFIG_MBEDTLS_SSL_ALPN=y
CONFIG_MBEDTLS_AES_ROM_TABLES=y
CONFIG_MBEDTLS_CIPHER_MODE_CBC_ENABLED=y
CONFIG_MBEDTLS_KEY_EXCHANGE_RSA_ENABLED=y
CONFIG_MBEDTLS_KEY_EXCHANGE_ECDHE_RSA_ENABLED=y
CONFIG_MBEDTLS_TLS_VERSION_1_0=y
CONFIG_MBEDTLS_TLS_VERSION_1_1=y
CONFIG_MBEDTLS_TLS_VERSION_1_2=y
CONFIG_MBEDTLS_CIPHER_AES_ENABLED=y
CONFIG_MBEDTLS_CIPHER=y
CONFIG_MBEDTLS_CTR_DRBG_ENABLED=y
CONFIG_MBEDTLS_ENTROPY_ENABLED=y
CONFIG_MBEDTLS_MD=y
CONFIG_MBEDTLS_MAC_MD5_ENABLED=y
CONFIG_MBEDTLS_HASH_MD5_ENABLED=y
CONFIG_MBEDTLS_MAC_SHA1_ENABLED=y
CONFIG_MBEDTLS_HASH_SHA1_ENABLED=y
CONFIG_MBEDTLS_MAC_SHA256_ENABLED=y
CONFIG_MBEDTLS_SHA256_SMALLER=y
CONFIG_MBEDTLS_HASH_SHA256_ENABLED=y
CONFIG_MBEDTLS_DTLS=y
CONFIG_MBEDTLS_SERVER_NAME_INDICATION=y
CONFIG_MBEDTLS_ECDH_C=y
CONFIG_MBEDTLS_ECP_C=y
CONFIG_MBEDTLS_CIPHER_GCM_ENABLED=y
CONFIG_MBEDTLS_ECP_DP_SECP256R1_ENABLED=y
CONFIG_MBEDTLS_MAC_SHA512_ENABLED=y
CONFIG_MBEDTLS_HASH_SHA512_ENABLED=y
CONFIG_MBEDTLS_PEM_CERTIFICATE_FORMAT=y
CONFIG_MBEDTLS_SSL_MAX_CONTENT_LEN=16384
CONFIG_MBEDTLS_INTERNAL_MEM_ALLOC=n
CONFIG_MBEDTLS_EXTERNAL_MEM_ALLOC=y

# Network
CONFIG_LWIP=y
CONFIG_WIFI=y
CONFIG_WIFI_LWIP_SAME_CORE=y
CONFIG_LWIP_OPTION_LWIP_DNS=y
CONFIG_LWIP_OPTION_SO_REUSE=y
CONFIG_LWIP_TX_BUF_COPY=y
CONFIG_WIFI_TX_BUF_COPY=y
CONFIG_ARCS_HAL_WLIF=y
CONFIG_ARCS_HAL_EVENT=y
CONFIG_ARCS_HAL_CLI_CMD=y
CONFIG_ARCS_HAL_UTILS=y
CONFIG_MODULE_ZE_TLS=y
CONFIG_MODULE_HTTPCLIENT=y
CONFIG_MODULE_NOPOLL=y
CONFIG_MODULE_CORESNTP=y

# Memory
CONFIG_MEM_CONFIG=n
CONFIG_MEM_CONFIG_USE_CUSTOM_FILE=y
CONFIG_HEAP_SIZE=0x5e00
CONFIG_PSRAM_HEAP_SIZE=0x700000
CONFIG_BACK_TRACE=y
CONFIG_DCACHE_ENABLE=y

# collection-c, cJSON
CONFIG_SDK_MODULE_COLLECTIONS_C=y
CONFIG_CORE_SPINLOCK=n
CONFIG_CJSON=y

# EasyFlash (KV)
CONFIG_SDK_MODULE_EASYFLASH=y

# Shell
CONFIG_SDK_MODULE_LETTER_SHELL=y
CONFIG_SDK_MODULE_LETTER_SHELL_CONFIG_FILE="shell_cfg_user.h"

# USB
CONFIG_TINY_USB=y
CONFIG_TINY_USB_USE_CUSTOM_CONFIG_FILE=y
CONFIG_TINY_USB_CONFIG_FILE="tusb_config.h"

# Disk / FS
CONFIG_DISK_DRIVER=y
CONFIG_DISK_DRIVER_SDMMC=y
CONFIG_DISK_DRIVER_FLASH=y
CONFIG_DISK_FLASH_START_ADDR=0xF00000
CONFIG_DISK_FLASH_MAX_RW_SIZE=4096
CONFIG_DISK_FLASH_ERASE_ALIGNMENT=4096
CONFIG_DISK_FLASH_ERASE_BLOCK_SIZE=4096
CONFIG_DISK_FLASH_SECTOR_SIZE=4096
CONFIG_DISK_FLASH_VOLUME_SIZE=1048576
CONFIG_LSFS=y
CONFIG_LSFS_FAT=y
CONFIG_TUSB_APP_CLASS=y
CONFIG_ADB_SYNC=y
CONFIG_ADB_SHELL=y
CONFIG_ADB_SHELL_BUFFER_SIZE=1024
CONFIG_ADB_PUSH_PULL_DEFAULT_ROOT="/SD:/adb/"
CONFIG_FS_ENV_MEMORY_MANAGEMENT_USE_PSRAM=y

# WiFi Manager
CONFIG_WIFI_MANAGER=y
CONFIG_ARCS_HAL_WCND_RF_BOARD_VER=4
CONFIG_ARCS_HAL_WCND_RF_SELFCALI_FROM_NV=n
CONFIG_WIFI_MGR_NVS_PARTITION_OFFSET=0xff0000

# LISA porting
CONFIG_LISA_PORTING=y
CONFIG_LISA_OS=y
CONFIG_LISA_KV=y
CONFIG_LISA_NETWORK=y
CONFIG_LISA_WIFI=y

# Lisa modules
CONFIG_SDK_MODULE_SPEEXDSP=y
CONFIG_SDK_MODULE_LISA_PLAYER=y
CONFIG_SDK_MODULE_COREHTTP=y
CONFIG_SDK_MODULE_MEMPOOL=y

# Log
CONFIG_LOG=y
CONFIG_LOG_MODE_ASYNC=y
CONFIG_EASYLOGGER_LOG_MODE_ASYNC=y
CONFIG_EASYLOGGER_USE_POSIX_TIME=y
CONFIG_SYSLOG_PRINTK_REDIRECT=y
CONFIG_SYSLOG_PRINTF_REDIRECT=n

# IPC (双核)
CONFIG_ARCS_HAL_LSF=y
CONFIG_IPC_LSF=y
CONFIG_LSF_CLIENT=y
CONFIG_ARCS_HAL_IPC=y
CONFIG_ARCS_HAL_FLASH_IF=y
CONFIG_ARCS_HAL_IPC_FLASH_AGENT=y
CONFIG_ARCS_HAL_IPC_HALT_PEER_CORE=y
CONFIG_LISA_FLASH_ARCS_HALT_REMOTE_CORE=y
CONFIG_LISA_FLASH_MSG=y

# MAC
CONFIG_MAC_MANAGER=y
CONFIG_MAC_MANAGER_MAC_BY_CHIP_ID=y
CONFIG_MAC_EFUSE_ENABLE=y

# NVS
CONFIG_ARCS_HAL_NVS=y

# BLE
CONFIG_BLE=y
CONFIG_LISA_BLUETOOTH=y
CONFIG_BLE_PROFILE_HOGPD=y
CONFIG_BLE_PROFILE_NETCFG_BLES=y
CONFIG_BLE_PROFILE_BASS=y

# Lisa KV
CONFIG_LISA_KV_TYPE_EF=y

# ebus
CONFIG_EBUS=y

# GPDMA
CONFIG_ARCS_GPDMA_FULL_INIT=y

# Audio
CONFIG_LITE_ADC=y
CONFIG_AADC_LR_MIX=y
CONFIG_LITE_AADC_RECV_CNTS=50
CONFIG_ECHO_RECV_CNTS=50
CONFIG_LITE_DAC=y
CONFIG_DAC_ECHO_ENABLE=y
CONFIG_LISA_AUDIO_DEVICE=y
CONFIG_LISA_AUDIO_PLAY_ECHO_ENABLE=y
CONFIG_PA_PORT=1
CONFIG_PA_PIN=8
CONFIG_PA_FUNC=0
CONFIG_SDK_MODULE_MP3_DECODER=y
CONFIG_SDK_MODULE_AAC_DECODER=y

# ACOMP (单麦算法)
CONFIG_ACOMP=y
CONFIG_ACOMP_WAKEUP=y
CONFIG_ACOMP_WAKEUP_ALGORITHM_TYPE_SINGLE_MIC=y
CONFIG_ACOMP_WAKEUP_RES_CAE_ESR_MLP_ADDRESS=0x30200000
CONFIG_ACOMP_WAKEUP_RES_CAE_ESR_MLP_LENGTH=1431296
CONFIG_ACOMP_WAKEUP_RES_AI_WRAP_ADDRESS=0x304D0000
CONFIG_ACOMP_WAKEUP_RES_AI_WRAP_LENGTH=763
CONFIG_ACOMP_LOGGER=y

# 云端 (LSChat)
CONFIG_LS_CHAT=y
CONFIG_LS_CHAT_MCP_V2=y
CONFIG_SERVER_VOICE_LSCHAT=y
CONFIG_NOPOLL_DELIVER_PONG_FRAME_ENABLED=y
CONFIG_CLOUD_PRODUCT_ID_DEFAULT="TODO-REPLACE-WITH-ACTUAL-PRODUCT-ID"
CONFIG_CLOUD_SECRET_ID_DEFAULT="TODO-REPLACE-WITH-ACTUAL-SECRET-ID"
CONFIG_CLOUD_FULL_DUPLEX_ENABLE=y
CONFIG_CLOUD_STAGING_MODE_ENABLE=n
CONFIG_CLOUD_FULL_DUPLEX_TIMEOUT_MS=30000

# Board
CONFIG_BOARDS_CHOICE_ARCS_MINI=y
CONFIG_BOARDS_CHOICE_CUSTOM=y
CONFIG_BOOT=n
CONFIG_BOOT_WITH_WATCHDOG=y
CONFIG_WATCHDOG_ENABLE=n
CONFIG_FREERTOS_FAST_FUNC_SECTION=".text"
CONFIG_ARCS_HAL_DCACHE_COHERENT=n
CONFIG_ARCS_HAL_IC_MUTEX=n
CONFIG_ARCS_HAL_WCND_GPADC_IC_MUTEX=n

# UART devices
CONFIG_LISA_DEVICE=y
CONFIG_LISA_UART_DEVICE=y
CONFIG_LISA_UART0=y
CONFIG_LISA_UART2=y
CONFIG_LISA_UART3=y

# GPIO
CONFIG_LISA_GPIO_DEVICE=y
CONFIG_LISA_GPIOB=y

# Shell
CONFIG_LISA_SHELL=y
CONFIG_SYSLOG_UART_BACKEND=y

# HTTP / WebSocket
CONFIG_LISA_WEBSOCKET=y
CONFIG_LISA_HTTP=y
CONFIG_LISA_NET=y
CONFIG_SAL_USING_POSIX=y
CONFIG_DISK_MEM=n
CONFIG_DISK_MEM_SERVER=n

# cAT AT 命令框架
CONFIG_SDK_MODULE_CAT=y
CONFIG_SDK_MODULE_CAT_UNSOLICITED_BUFFER_SIZE=8
CONFIG_SDK_MODULE_CAT_UART_RX_TASK_STACK_SIZE=1024
CONFIG_SDK_MODULE_CAT_UART_RX_TASK_PRIORITY=10
CONFIG_SDK_MODULE_CAT_UART_PROC_TASK_STACK_SIZE=4096
CONFIG_SDK_MODULE_CAT_UART_PROC_TASK_PRIORITY=10
```

**Step 2: 验证文件存在**

Run: `wc -l apps/sunra-e-bike/prj.conf`
Expected: 非空文件

---

## Task 3: 创建品类目录 src/category/ebike/

**Files:**
- Create: `src/category/ebike/CMakeLists.txt`
- Create: `src/category/ebike/pdk_player.c`
- Modify: `src/category/Kconfig` — 添加 `CATEGORY_EBIKE` 选项
- Modify: `src/category/CMakeLists.txt` — 添加 ebike 条件分支

**Step 1: 创建 src/category/ebike/CMakeLists.txt**

```cmake
listenai_include_directories(./)
listenai_library_sources(
    pdk_player.c
)
```

**Step 2: 创建 src/category/ebike/pdk_player.c**

简化版的 voice_player，去掉 MCP 工具和离线命令映射：

```c
#include <string.h>

#include "sys_init.h"
#include "pdk_msg.h"
#include "app_datas.h"
#include "player_mgr.h"

#include "FreeRTOS.h"
#include "task.h"

#define TAG "ebike.player"
#include "lisa_log.h"

static void pdk_player_play_msg(void *unused, uint32_t msg_id, void *data, uint32_t len,
                                  void *user_data)
{
    struct app_datas *app_datas = get_app_datas();
    if (app_datas == NULL) {
        LOGW("Invalid app_datas");
        return;
    }
    switch (msg_id) {
    case PDK_MSG_WAKEUP_KEYWORD:
        LOGI("Wakeup keyword detected");
        break;
    case PDK_MSG_CLOUD_CLOUD_AUTH_SUCCESS:
        LOGI("Cloud auth success");
        break;
    case PDK_MSG_CLOUD_CLOUD_AUTH_FAILED:
        LOGI("Cloud auth failed");
        break;
    case PDK_MSG_WIFI_DISCONNECTED:
        LOGI("WiFi disconnected");
        break;
    case PDK_MSG_CLOUD_TTS_URL:
        if (data != NULL) {
            LOGI("Play TTS url: %s", (char *)data);
            player_mgr_play(TTS, (char *)data, 0);
        }
        break;
    default:
        break;
    }
}

static void pdk_player_play_control(void *unused, uint32_t msg_id, void *data, uint32_t len,
                                      void *user_data)
{
    switch (msg_id) {
    case PDK_MSG_PLAY_CONTROL_PLAY:
        player_mgr_resume(CONTENT);
        break;
    case PDK_MSG_PLAY_CONTROL_PAUSE:
        player_mgr_pause(CONTENT);
        break;
    case PDK_MSG_PLAY_CONTROL_NEXT:
        player_mgr_play_next(CONTENT);
        break;
    case PDK_MSG_PLAY_CONTROL_PREVIOUS:
        player_mgr_play_prev(CONTENT);
        break;
    default:
        break;
    }
}

static void pdk_player_ready(void *unused, uint32_t msg_id, void *data, uint32_t len,
                               void *user_data)
{
    LISA_LOGI(TAG, "pdk_player_ready");
    pdk_msg_sub(PDK_MSG_WAKEUP_KEYWORD, pdk_player_play_msg, NULL);
    pdk_msg_sub(PDK_MSG_CLOUD_CLOUD_AUTH_SUCCESS, pdk_player_play_msg, NULL);
    pdk_msg_sub(PDK_MSG_CLOUD_CLOUD_AUTH_FAILED, pdk_player_play_msg, NULL);
    pdk_msg_sub(PDK_MSG_WIFI_DISCONNECTED, pdk_player_play_msg, NULL);
    pdk_msg_sub(PDK_MSG_CLOUD_TTS_URL, pdk_player_play_msg, NULL);
    pdk_msg_sub(PDK_MSG_PLAY_CONTROL_PLAY, pdk_player_play_control, NULL);
    pdk_msg_sub(PDK_MSG_PLAY_CONTROL_PAUSE, pdk_player_play_control, NULL);
    pdk_msg_sub(PDK_MSG_PLAY_CONTROL_NEXT, pdk_player_play_control, NULL);
    pdk_msg_sub(PDK_MSG_PLAY_CONTROL_PREVIOUS, pdk_player_play_control, NULL);
}

static int pdk_player_init(void)
{
    LISA_LOGI(TAG, "pdk_player_init");
    pdk_msg_sub(PDK_MSG_PLATFORM_READY, pdk_player_ready, NULL);
    return 0;
}

SYS_INIT(pdk_player_init, SYS_INIT_LEVEL_PRE_APPLICATION, 50);
```

**Step 3: 修改 src/category/Kconfig**

在 `choice APPLICATION_CATEORY` 中增加 `CATEGORY_EBIKE`，在底部增加 `orsource "ebike/Kconfig"`：

```diff
 choice APPLICATION_CATEORY
     prompt "Select Application cateory"
     default CATEGORY_YUBA

     config CATEGORY_YUBA
         bool "Yuba"

     config CATEGORY_EVB
         bool "evb board"

+    config CATEGORY_EBIKE
+        bool "E-Bike (sunra)"
+
 endchoice

 orsource "comm/Kconfig"
 orsource "evb/Kconfig"
 orsource "yuba/Kconfig"
+orsource "ebike/Kconfig"
```

**Step 4: 修改 src/category/CMakeLists.txt**

增加 `CATEGORY_EBIKE` 分支：

```diff
 add_subdirectory(comm)

 if (CONFIG_CATEGORY_YUBA)
 add_subdirectory(yuba)
 elseif (CONFIG_CATEGORY_EVB)
 add_subdirectory(evb)
 elseif (CONFIG_CATEGORY_ROBOT)
 add_subdirectory(robot)
+elseif (CONFIG_CATEGORY_EBIKE)
+add_subdirectory(ebike)
 endif()
```

**Step 5: 提交**

```bash
git add src/category/ebike/ src/category/Kconfig src/category/CMakeLists.txt
git commit -m "feat(ebike): add ebike category with voice player"
```

---

## Task 4: 创建 AT 服务层 — 基础框架

**Files:**
- Create: `apps/sunra-e-bike/at_service/CMakeLists.txt`
- Create: `apps/sunra-e-bike/at_service/at_service.h`
- Create: `apps/sunra-e-bike/at_service/at_service.c`

**Step 1: 创建 CMakeLists.txt**

```cmake
listenai_library_named(at_service)

listenai_library_sources(
    at_service.c
    at_cmd_voice.c
    at_cmd_net.c
    at_cmd_bt.c
    at_cmd_mode.c
    at_cmd_audio.c
    at_cmd_ota.c
)

listenai_include_directories(${CMAKE_CURRENT_SOURCE_DIR})
```

**Step 2: 创建 at_service.h**

```c
#ifndef __AT_SERVICE_H__
#define __AT_SERVICE_H__

#include "cat.h"
#include "cat_uart_adapter.h"

#ifdef __cplusplus
extern "C" {
#endif

/* AT command group declarations — each module registers its own group */
extern struct cat_command_group at_cmd_group_voice;
extern struct cat_command_group at_cmd_group_net;
extern struct cat_command_group at_cmd_group_bt;
extern struct cat_command_group at_cmd_group_mode;
extern struct cat_command_group at_cmd_group_audio;
extern struct cat_command_group at_cmd_group_ota;

/**
 * @brief Get the cAT object for uart2 (仪表 SoC)
 */
struct cat_object *at_service_get_cat_uart2(void);

/**
 * @brief Get the cAT object for uart3 (MCU)
 */
struct cat_object *at_service_get_cat_uart3(void);

/**
 * @brief Initialize AT service (both UART channels)
 * @return 0 on success
 */
int at_service_init(void);

/**
 * @brief Send URC to both UART channels
 */
void at_service_send_urc_read(struct cat_command *cmd);

#ifdef __cplusplus
}
#endif

#endif /* __AT_SERVICE_H__ */
```

**Step 3: 创建 at_service.c**

```c
#include "at_service.h"
#include "sys_init.h"

#define TAG "at_service"
#include "lisa_log.h"

/* ---- cAT instances ---- */
static struct cat_object s_cat_uart2;
static struct cat_object s_cat_uart3;

static cat_uart_adapter_t *s_adapter_uart2;
static cat_uart_adapter_t *s_adapter_uart3;

/* ---- Command groups ---- */
static struct cat_command_group *s_cmd_groups[] = {
    &at_cmd_group_voice,
    &at_cmd_group_net,
    &at_cmd_group_bt,
    &at_cmd_group_mode,
    &at_cmd_group_audio,
    &at_cmd_group_ota,
};

#define CMD_GROUP_NUM (sizeof(s_cmd_groups) / sizeof(s_cmd_groups[0]))

/* ---- Working buffers ---- */
static uint8_t s_cat_buf_uart2[512];
static uint8_t s_cat_buf_uart3[512];

/* ---- Descriptors ---- */
static struct cat_descriptor s_cat_desc_uart2 = {
    .cmd_group = s_cmd_groups,
    .cmd_group_num = CMD_GROUP_NUM,
    .buf = s_cat_buf_uart2,
    .buf_size = sizeof(s_cat_buf_uart2),
};

static struct cat_descriptor s_cat_desc_uart3 = {
    .cmd_group = s_cmd_groups,
    .cmd_group_num = CMD_GROUP_NUM,
    .buf = s_cat_buf_uart3,
    .buf_size = sizeof(s_cat_buf_uart3),
};

struct cat_object *at_service_get_cat_uart2(void)
{
    return &s_cat_uart2;
}

struct cat_object *at_service_get_cat_uart3(void)
{
    return &s_cat_uart3;
}

void at_service_send_urc_read(struct cat_command *cmd)
{
    cat_trigger_unsolicited_read(&s_cat_uart2, cmd);
    cat_trigger_unsolicited_read(&s_cat_uart3, cmd);
}

int at_service_init(void)
{
    LISA_LOGI(TAG, "AT service init");

    /* uart2 — 仪表 SoC */
    cat_uart_config_t uart2_cfg = {
        .uart_device_name = "uart2",
        .baudrate = 921600,
    };
    s_adapter_uart2 = cat_uart_adapter_init(&uart2_cfg);
    if (s_adapter_uart2 == NULL) {
        LISA_LOGE(TAG, "Failed to init uart2 adapter");
        return -1;
    }
    cat_uart_adapter_start_service(s_adapter_uart2, &s_cat_uart2, &s_cat_desc_uart2);
    LISA_LOGI(TAG, "uart2 AT service started");

    /* uart3 — MCU */
    cat_uart_config_t uart3_cfg = {
        .uart_device_name = "uart3",
        .baudrate = 921600,
    };
    s_adapter_uart3 = cat_uart_adapter_init(&uart3_cfg);
    if (s_adapter_uart3 == NULL) {
        LISA_LOGE(TAG, "Failed to init uart3 adapter");
        return -1;
    }
    cat_uart_adapter_start_service(s_adapter_uart3, &s_cat_uart3, &s_cat_desc_uart3);
    LISA_LOGI(TAG, "uart3 AT service started");

    return 0;
}
```

**Step 4: 验证文件结构**

Run: `ls apps/sunra-e-bike/at_service/`
Expected: CMakeLists.txt, at_service.h, at_service.c

---

## Task 5: 实现语音交互 AT 命令 (3.1)

**Files:**
- Create: `apps/sunra-e-bike/at_service/at_cmd_voice.h`
- Create: `apps/sunra-e-bike/at_service/at_cmd_voice.c`

**Step 1: 创建 at_cmd_voice.h**

```c
#ifndef __AT_CMD_VOICE_H__
#define __AT_CMD_VOICE_H__

#include "cat.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Initialize voice AT command ebus subscriptions.
 *        Called after platform is ready.
 */
void at_cmd_voice_ebus_init(void);

#ifdef __cplusplus
}
#endif

#endif /* __AT_CMD_VOICE_H__ */
```

**Step 2: 创建 at_cmd_voice.c**

```c
#include <string.h>
#include <stdio.h>

#include "at_service.h"
#include "at_cmd_voice.h"
#include "pdk_msg.h"
#include "pdk_cloud.h"
#include "app_datas.h"
#include "sys_init.h"

#define TAG "at.voice"
#include "lisa_log.h"

/* ======== State ======== */

static int32_t s_voice_state = 0;      /* 0=未启动, 1=已启动 */
static int32_t s_voice_mode = 0;       /* 0=单次, 1=连续 */
static int32_t s_voice_active = 0;     /* 0=空闲, 1=对话中 */
static int32_t s_dialog_state = 0;     /* 0=空闲, 1=识别, 2=思考, 3=回复 */

static char s_user_info[128] = {0};
static char s_vehicle_info[128] = {0};

/* ======== AT+VOICEINIT ======== */

static struct cat_variable voiceinit_vars[] = {
    {
        .name = "user_info",
        .type = CAT_VAR_BUF_STRING,
        .data = s_user_info,
        .data_size = sizeof(s_user_info),
        .access = CAT_VAR_ACCESS_READ_WRITE,
    },
    {
        .name = "vehicle_info",
        .type = CAT_VAR_BUF_STRING,
        .data = s_vehicle_info,
        .data_size = sizeof(s_vehicle_info),
        .access = CAT_VAR_ACCESS_READ_WRITE,
    },
};

static cat_return_state voiceinit_write(const struct cat_command *cmd, const uint8_t *data,
                                        const size_t data_size, const size_t args_num)
{
    LOGI("VOICEINIT write: user=%s vehicle=%s", s_user_info, s_vehicle_info);
    s_voice_state = 1;
    /* TODO: 使用 user_info/vehicle_info 配置云端连接参数 */
    return CAT_RETURN_STATE_OK;
}

static cat_return_state voiceinit_read(const struct cat_command *cmd, uint8_t *data,
                                       size_t *data_size, const size_t max_data_size)
{
    *data_size = snprintf((char *)data, max_data_size, "\r\n+VOICEINIT:%d,%s,%s",
                          s_voice_state, s_user_info, s_vehicle_info);
    return CAT_RETURN_STATE_DATA_OK;
}

/* ======== AT+VOICEERM ======== */

static cat_return_state voiceerm_run(const struct cat_command *cmd)
{
    LOGI("VOICEERM: stopping voice service");
    s_voice_state = 0;
    s_voice_active = 0;
    s_dialog_state = 0;
    pdk_cloud_chat_stop();
    return CAT_RETURN_STATE_OK;
}

/* ======== AT+VOICEMODE ======== */

static struct cat_variable voicemode_vars[] = {
    {
        .name = "mode",
        .type = CAT_VAR_INT_DEC,
        .data = &s_voice_mode,
        .data_size = sizeof(s_voice_mode),
        .access = CAT_VAR_ACCESS_READ_WRITE,
    },
};

static cat_return_state voicemode_write(const struct cat_command *cmd, const uint8_t *data,
                                        const size_t data_size, const size_t args_num)
{
    LOGI("VOICEMODE write: mode=%d", s_voice_mode);
    if (s_voice_mode != 0 && s_voice_mode != 1) {
        s_voice_mode = 0;
        return CAT_RETURN_STATE_ERROR;
    }
    /* Update full_duplex mode in app_datas */
    struct app_datas *app_datas = get_app_datas();
    if (app_datas != NULL) {
        app_datas->full_duplex = (s_voice_mode == 1) ? 1 : 0;
    }
    return CAT_RETURN_STATE_OK;
}

static cat_return_state voicemode_read(const struct cat_command *cmd, uint8_t *data,
                                       size_t *data_size, const size_t max_data_size)
{
    *data_size = snprintf((char *)data, max_data_size, "\r\n+VOICEMODE:%d", s_voice_mode);
    return CAT_RETURN_STATE_DATA_OK;
}

/* ======== AT+VOICESTART ======== */

static cat_return_state voicestart_run(const struct cat_command *cmd)
{
    LOGI("VOICESTART: starting voice dialog");
    if (s_voice_state == 0) {
        LOGW("Voice service not initialized");
        return CAT_RETURN_STATE_ERROR;
    }
    /* Trigger button wakeup start via ebus */
    pdk_msg_pub(PDK_MSG_WAKEUP_BUTTON_START, NULL, 0);
    s_voice_active = 1;
    return CAT_RETURN_STATE_OK;
}

static cat_return_state voicestart_read(const struct cat_command *cmd, uint8_t *data,
                                        size_t *data_size, const size_t max_data_size)
{
    *data_size = snprintf((char *)data, max_data_size, "\r\n+VOICESTART:%d", s_voice_active);
    return CAT_RETURN_STATE_DATA_OK;
}

/* ======== AT+VOICESTOP ======== */

static cat_return_state voicestop_run(const struct cat_command *cmd)
{
    LOGI("VOICESTOP: force stopping voice dialog");
    pdk_cloud_chat_stop();
    s_voice_active = 0;
    s_dialog_state = 0;
    return CAT_RETURN_STATE_OK;
}

/* ======== URC Commands (for unsolicited reporting) ======== */

/* +VOICESTATE:<state> */
static int32_t s_urc_voice_state = 0;
static struct cat_variable voicestate_urc_vars[] = {
    {
        .name = "state",
        .type = CAT_VAR_INT_DEC,
        .data = &s_urc_voice_state,
        .data_size = sizeof(s_urc_voice_state),
        .access = CAT_VAR_ACCESS_READ_ONLY,
    },
};

static cat_return_state voicestate_urc_read(const struct cat_command *cmd, uint8_t *data,
                                            size_t *data_size, const size_t max_data_size)
{
    *data_size = snprintf((char *)data, max_data_size, "\r\n+VOICESTATE:%d", s_urc_voice_state);
    return CAT_RETURN_STATE_DATA_OK;
}

/* +VOICEASR:<state>,<text> */
static int32_t s_urc_asr_state = 0;
static char s_urc_asr_text[256] = {0};
static struct cat_variable voiceasr_urc_vars[] = {
    {
        .name = "state",
        .type = CAT_VAR_INT_DEC,
        .data = &s_urc_asr_state,
        .data_size = sizeof(s_urc_asr_state),
        .access = CAT_VAR_ACCESS_READ_ONLY,
    },
    {
        .name = "text",
        .type = CAT_VAR_BUF_STRING,
        .data = s_urc_asr_text,
        .data_size = sizeof(s_urc_asr_text),
        .access = CAT_VAR_ACCESS_READ_ONLY,
    },
};

static cat_return_state voiceasr_urc_read(const struct cat_command *cmd, uint8_t *data,
                                          size_t *data_size, const size_t max_data_size)
{
    *data_size = snprintf((char *)data, max_data_size, "\r\n+VOICEASR:%d,%s", s_urc_asr_state,
                          s_urc_asr_text);
    return CAT_RETURN_STATE_DATA_OK;
}

/* +VOICEFINISH */
static cat_return_state voicefinish_urc_read(const struct cat_command *cmd, uint8_t *data,
                                             size_t *data_size, const size_t max_data_size)
{
    *data_size = snprintf((char *)data, max_data_size, "\r\n+VOICEFINISH");
    return CAT_RETURN_STATE_DATA_OK;
}

/* ======== Command table ======== */

static struct cat_command s_voice_cmds[] = {
    {
        .name = "+VOICEINIT",
        .description = "Start/query voice service",
        .write = voiceinit_write,
        .read = voiceinit_read,
        .var = voiceinit_vars,
        .var_num = sizeof(voiceinit_vars) / sizeof(voiceinit_vars[0]),
    },
    {
        .name = "+VOICEERM",
        .description = "Stop voice service",
        .run = voiceerm_run,
    },
    {
        .name = "+VOICEMODE",
        .description = "Voice dialog mode",
        .write = voicemode_write,
        .read = voicemode_read,
        .var = voicemode_vars,
        .var_num = sizeof(voicemode_vars) / sizeof(voicemode_vars[0]),
    },
    {
        .name = "+VOICESTART",
        .description = "Start voice dialog",
        .run = voicestart_run,
        .read = voicestart_read,
    },
    {
        .name = "+VOICESTOP",
        .description = "Force stop voice dialog",
        .run = voicestop_run,
    },
    /* URC-only commands (not callable by host, used for unsolicited reporting) */
    {
        .name = "+VOICESTATE",
        .description = "Voice state URC",
        .read = voicestate_urc_read,
        .var = voicestate_urc_vars,
        .var_num = sizeof(voicestate_urc_vars) / sizeof(voicestate_urc_vars[0]),
        .only_test = false,
    },
    {
        .name = "+VOICEASR",
        .description = "ASR text URC",
        .read = voiceasr_urc_read,
        .var = voiceasr_urc_vars,
        .var_num = sizeof(voiceasr_urc_vars) / sizeof(voiceasr_urc_vars[0]),
        .only_test = false,
    },
    {
        .name = "+VOICEFINISH",
        .description = "Voice dialog finish URC",
        .read = voicefinish_urc_read,
    },
};

struct cat_command_group at_cmd_group_voice = {
    .name = "voice",
    .cmd = s_voice_cmds,
    .cmd_num = sizeof(s_voice_cmds) / sizeof(s_voice_cmds[0]),
};

/* ======== ebus → URC bridge ======== */

static void on_cloud_iat_update(void *unused, uint32_t msg_id, void *data, uint32_t len,
                                void *user_data)
{
    if (data == NULL || len == 0) {
        return;
    }
    s_urc_asr_state = 0; /* intermediate */
    strncpy(s_urc_asr_text, (char *)data, sizeof(s_urc_asr_text) - 1);
    s_urc_asr_text[sizeof(s_urc_asr_text) - 1] = '\0';
    at_service_send_urc_read(&s_voice_cmds[6]); /* +VOICEASR */
}

static void on_cloud_iat_end(void *unused, uint32_t msg_id, void *data, uint32_t len,
                             void *user_data)
{
    if (data == NULL || len == 0) {
        return;
    }
    s_urc_asr_state = 1; /* final */
    strncpy(s_urc_asr_text, (char *)data, sizeof(s_urc_asr_text) - 1);
    s_urc_asr_text[sizeof(s_urc_asr_text) - 1] = '\0';
    at_service_send_urc_read(&s_voice_cmds[6]); /* +VOICEASR */
}

static void on_cloud_session_started(void *unused, uint32_t msg_id, void *data, uint32_t len,
                                     void *user_data)
{
    s_voice_active = 1;
    s_dialog_state = 1; /* 识别中 */
    s_urc_voice_state = 1;
    at_service_send_urc_read(&s_voice_cmds[5]); /* +VOICESTATE */
}

static void on_cloud_tts_text_start(void *unused, uint32_t msg_id, void *data, uint32_t len,
                                    void *user_data)
{
    s_dialog_state = 3; /* 回复中 */
    s_urc_voice_state = 3;
    at_service_send_urc_read(&s_voice_cmds[5]); /* +VOICESTATE */
}

static void on_cloud_session_finished(void *unused, uint32_t msg_id, void *data, uint32_t len,
                                      void *user_data)
{
    s_voice_active = 0;
    s_dialog_state = 0; /* 空闲 */
    s_urc_voice_state = 0;
    at_service_send_urc_read(&s_voice_cmds[5]); /* +VOICESTATE */
    at_service_send_urc_read(&s_voice_cmds[7]); /* +VOICEFINISH */
}

void at_cmd_voice_ebus_init(void)
{
    /* ASR text updates */
    pdk_msg_sub(PDK_MSG_CLOUD_IAT_UPDATE, on_cloud_iat_update, NULL);
    pdk_msg_sub(PDK_MSG_CLOUD_IAT_END, on_cloud_iat_end, NULL);

    /* Session lifecycle */
    pdk_msg_sub(PDK_MSG_CLOUD_SESSION_STARTED, on_cloud_session_started, NULL);
    pdk_msg_sub(PDK_MSG_CLOUD_TTS_TEXT_START, on_cloud_tts_text_start, NULL);
    pdk_msg_sub(PDK_MSG_CLOUD_SESSION_FINISHED, on_cloud_session_finished, NULL);
}

static int at_cmd_voice_init(void)
{
    LISA_LOGI(TAG, "at_cmd_voice_init");
    /* Subscribe to PLATFORM_READY to init ebus bridges after platform is ready */
    pdk_msg_sub(PDK_MSG_PLATFORM_READY,
                  (pdk_msg_cb_t)(void (*)(void))at_cmd_voice_ebus_init, NULL);
    return 0;
}

SYS_INIT(at_cmd_voice_init, SYS_INIT_LEVEL_PRE_APPLICATION, 55);
```

**Step 3: 提交**

```bash
git add apps/sunra-e-bike/at_service/at_cmd_voice.c apps/sunra-e-bike/at_service/at_cmd_voice.h
git commit -m "feat(ebike): implement voice interaction AT commands (3.1)"
```

---

## Task 6: 实现 Stub AT 命令 (3.2 ~ 3.6)

**Files:**
- Create: `apps/sunra-e-bike/at_service/at_cmd_net.c`
- Create: `apps/sunra-e-bike/at_service/at_cmd_bt.c`
- Create: `apps/sunra-e-bike/at_service/at_cmd_mode.c`
- Create: `apps/sunra-e-bike/at_service/at_cmd_audio.c`
- Create: `apps/sunra-e-bike/at_service/at_cmd_ota.c`

每个文件模式相同：注册命令名 + 返回 ERROR 的 stub handler。

**Step 1: 创建 at_cmd_net.c**

```c
#include "at_service.h"

static struct cat_command s_net_cmds[] = {
    { .name = "+NETEN",     .description = "Enable/disable 4G module" },
    { .name = "+NETSTATE",  .description = "Query 4G network state" },
    { .name = "+HTTPREQ",   .description = "HTTP/HTTPS request" },
    { .name = "+HTTPRESP",  .description = "HTTP response URC" },
    { .name = "+MQTTCONN",  .description = "Connect MQTT server" },
    { .name = "+MQTTDISC",  .description = "Disconnect MQTT" },
    { .name = "+MQTTSUB",   .description = "Subscribe MQTT topic" },
    { .name = "+MQTTUNSUB", .description = "Unsubscribe MQTT topic" },
    { .name = "+MQTTPUB",   .description = "Publish MQTT message" },
    { .name = "+MQTTSTATE", .description = "MQTT state URC" },
    { .name = "+MQTTRECV",  .description = "MQTT receive URC" },
};

struct cat_command_group at_cmd_group_net = {
    .name = "net",
    .cmd = s_net_cmds,
    .cmd_num = sizeof(s_net_cmds) / sizeof(s_net_cmds[0]),
};
```

**Step 2: 创建 at_cmd_bt.c**

```c
#include "at_service.h"

static struct cat_command s_bt_cmds[] = {
    { .name = "+BTSCAN",    .description = "Scan BT devices" },
    { .name = "+BTCONN",    .description = "Connect BT device" },
    { .name = "+BTDISCONN", .description = "Disconnect BT device" },
    { .name = "+BTINFO",    .description = "Query connected BT device" },
    { .name = "+BTDEL",     .description = "Delete paired BT device" },
    { .name = "+BTAUTO",    .description = "Auto-connect config" },
    { .name = "+BTMIC",     .description = "Query BT device MIC capability" },
    { .name = "+BTSTATE",   .description = "BT connection state URC" },
    { .name = "+BTEVENT",   .description = "BT headset event URC" },
};

struct cat_command_group at_cmd_group_bt = {
    .name = "bt",
    .cmd = s_bt_cmds,
    .cmd_num = sizeof(s_bt_cmds) / sizeof(s_bt_cmds[0]),
};
```

**Step 3: 创建 at_cmd_mode.c**

```c
#include "at_service.h"

static struct cat_command s_mode_cmds[] = {
    { .name = "+MODE",      .description = "Query/switch work mode" },
    { .name = "+MODESTATE", .description = "Mode switch result URC" },
};

struct cat_command_group at_cmd_group_mode = {
    .name = "mode",
    .cmd = s_mode_cmds,
    .cmd_num = sizeof(s_mode_cmds) / sizeof(s_mode_cmds[0]),
};
```

**Step 4: 创建 at_cmd_audio.c**

```c
#include "at_service.h"

static struct cat_command s_audio_cmds[] = {
    { .name = "+I2SCFG",   .description = "Configure I2S parameters" },
    { .name = "+VOLUME",   .description = "Volume control" },
    { .name = "+AUDIODEV", .description = "Query audio device routing" },
};

struct cat_command_group at_cmd_group_audio = {
    .name = "audio",
    .cmd = s_audio_cmds,
    .cmd_num = sizeof(s_audio_cmds) / sizeof(s_audio_cmds[0]),
};
```

**Step 5: 创建 at_cmd_ota.c**

```c
#include "at_service.h"

static struct cat_command s_ota_cmds[] = {
    { .name = "+OTAVER",    .description = "Query firmware version" },
    { .name = "+OTACHECK",  .description = "Check for updates" },
    { .name = "+OTASTART",  .description = "Start OTA upgrade" },
    { .name = "+OTASTOP",   .description = "Abort OTA upgrade" },
    { .name = "+OTAREBOOT", .description = "Reboot after OTA" },
    { .name = "+OTANOTIFY", .description = "New version notification URC" },
    { .name = "+OTASTATE",  .description = "OTA state URC" },
    { .name = "+OTAPROG",   .description = "Download progress URC" },
};

struct cat_command_group at_cmd_group_ota = {
    .name = "ota",
    .cmd = s_ota_cmds,
    .cmd_num = sizeof(s_ota_cmds) / sizeof(s_ota_cmds[0]),
};
```

**Step 6: 提交**

```bash
git add apps/sunra-e-bike/at_service/at_cmd_net.c \
        apps/sunra-e-bike/at_service/at_cmd_bt.c \
        apps/sunra-e-bike/at_service/at_cmd_mode.c \
        apps/sunra-e-bike/at_service/at_cmd_audio.c \
        apps/sunra-e-bike/at_service/at_cmd_ota.c
git commit -m "feat(ebike): add stub AT command groups for net/bt/mode/audio/ota"
```

---

## Task 7: 创建 main.c 入口

**Files:**
- Create: `apps/sunra-e-bike/main.c`

**Step 1: 创建 main.c**

```c
#include "at_service.h"

#include "FreeRTOS.h"
#include "task.h"
#include "project_version.h"

#define TAG "main"
#include "lisa_log.h"

int main(int argc, char **argv)
{
    LISA_LOGI(TAG, "sunra-e-bike version: %s-%s", PROJECT_VERSION_STR, PROJECT_VERSION_COMMIT);

    boot_watchdog_feed();

    /* Initialize AT command service (uart2 + uart3) */
    at_service_init();

    while (1) {
        boot_watchdog_feed();
        vTaskDelay(pdMS_TO_TICKS(100));
    }

    return 0;
}
```

**Step 2: 提交**

```bash
git add apps/sunra-e-bike/main.c
git commit -m "feat(ebike): add main entry point"
```

---

## Task 8: 复制必要的配置文件

**Files:**
- Copy: `apps/sunra-e-bike/app-config-tls-generic.h` (from `apps/aopu-yuba/`)
- Copy: `apps/sunra-e-bike/shell_cfg_user.h` (if exists in aopu-yuba, or from SDK)
- Copy: `apps/sunra-e-bike/tusb_config.h` (from `apps/aopu-yuba/`)

**Step 1: 复制 TLS, shell, USB 配置头文件**

从 `apps/aopu-yuba/` 复制这些构建所需的配置头文件到 `apps/sunra-e-bike/`。这些文件被 prj.conf 中的 `CONFIG_MBEDTLS_CFG_FILE`、`CONFIG_SDK_MODULE_LETTER_SHELL_CONFIG_FILE`、`CONFIG_TINY_USB_CONFIG_FILE` 引用。

**Step 2: 验证所有文件就位**

Run: `find apps/sunra-e-bike/ -type f | sort`
Expected: 完整的文件列表

**Step 3: 整体提交**

```bash
git add apps/sunra-e-bike/
git commit -m "feat(ebike): complete sunra-e-bike project scaffolding"
```

---

## Task 9: 编译验证

**Step 1: 尝试构建 CP 固件**

Run: `./build.sh -S ./apps/sunra-e-bike -C`

根据错误逐步修复（可能需要调整 include 路径、缺失的头文件引用、Kconfig 依赖等）。

**Step 2: 修复编译错误**

常见问题：
- 缺少 `shell_cfg_user.h` → 从 aopu-yuba 复制
- `pdk_cloud.h` include 路径 → 通过 `src/` 子目录自动包含
- `project_version.h` → 由 version.cmake 自动生成
- cAT API 参数类型不匹配 → 参考 `arcs-sdk/modules/cAT/src/cat.h` 调整

**Step 3: 构建通过后提交**

```bash
git add -u
git commit -m "fix(ebike): resolve build errors for initial compilation"
```

---

## Task 10: 禁用 uart3 的 AT+NETEN 命令

**Files:**
- Modify: `apps/sunra-e-bike/at_service/at_service.c`

**Step 1: 在 uart3 启动后禁用 NETEN**

在 `at_service_init()` 中，uart3 初始化之后，找到 `+NETEN` 命令并设置 `disable = true`：

```c
/* uart3 启动后，禁用 AT+NETEN (仅 uart2 支持) */
struct cat_command const *neten_cmd = cat_search_command_by_name(&s_cat_uart3, "+NETEN");
if (neten_cmd != NULL) {
    /* cat_command.disable 是 bool 字段，需要 const_cast */
    ((struct cat_command *)neten_cmd)->disable = true;
    LISA_LOGI(TAG, "Disabled AT+NETEN on uart3");
}
```

注意：由于 uart2 和 uart3 共享同一个命令数组指针，需要为 uart3 创建独立的命令表副本，或者改用两套独立的 command group 数组。更简单的做法：在 uart3 的 descriptor 中使用独立的 command group 数组，其中 net group 不包含 NETEN。

实际实现时可在 at_cmd_net.c 中拆分为 `at_cmd_group_net_full`（含 NETEN）和 `at_cmd_group_net_mcu`（不含 NETEN），at_service.c 为两个 UART 使用不同的 group 数组。

**Step 2: 提交**

```bash
git add apps/sunra-e-bike/at_service/
git commit -m "feat(ebike): disable AT+NETEN on uart3 (MCU channel)"
```

---

## 最终文件清单

```
apps/sunra-e-bike/
├── CMakeLists.txt
├── Kconfig
├── prj.conf
├── main.c
├── memap.h
├── version
├── version.cmake
├── version.h.in
├── app-config-tls-generic.h
├── shell_cfg_user.h
├── tusb_config.h
├── at_service/
│   ├── CMakeLists.txt
│   ├── at_service.h
│   ├── at_service.c
│   ├── at_cmd_voice.h
│   ├── at_cmd_voice.c
│   ├── at_cmd_net.c
│   ├── at_cmd_bt.c
│   ├── at_cmd_mode.c
│   ├── at_cmd_audio.c
│   └── at_cmd_ota.c
└── docs/                    (已有)

src/category/ebike/
├── CMakeLists.txt
└── pdk_player.c

src/category/Kconfig          (修改: 增加 CATEGORY_EBIKE)
src/category/CMakeLists.txt   (修改: 增加 ebike 分支)
```
