# 二轮车语音模块测试工装 Implementation Plan

> **For agentic workers:** REQUIRED: Use superpowers:subagent-driven-development (if subagents available) or superpowers:executing-plans to implement this plan. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Build a test fixture firmware that simulates the dashboard SOC role, enabling developers to test AI Module functionality via Shell commands, BT Sink audio, I2S bridging, and AT command passthrough.

**Architecture:** The tester is a standalone firmware under `apps/sunra-e-bike/tester/`, sharing the same board hardware but with a radically simplified software stack — no WiFi, no cloud, no algorithm, no ebus. BT configured as Sink (receive phone audio) instead of Source. I2S configured as Master (provide clock to AI Module). A custom AT client sends commands over UART1 and parses responses/URCs. Shell commands provide the developer interface.

**Tech Stack:** C (ARCS SDK), FreeRTOS, lisa_bluetooth (Sink), lisa_i2s (Master), lisa_uart, cAT (AT 命令框架), letter-shell, bt_audio_framework (virtual interface), USB/ADB

**约束:** 不修改被测工程（sunra-e-bike）的源码和通讯协议，严格按照现有 AT 协议规范设计测试工装。

**Spec:** `docs/superpowers/specs/2026-03-12-ebike-tester-design.md`

---

## File Structure

```
apps/sunra-e-bike/tester/
├── CMakeLists.txt              # Build entry — includes SDK, board, local sources only
├── Kconfig                     # App-level Kconfig (selects dependencies, NO CATEGORY)
├── prj.conf                    # Kconfig values (BT Sink, I2S, UART, Shell, no WiFi/cloud/algo)
├── memap.h                     # Memory map (symlink or copy from parent)
├── version.cmake               # Version extraction (reuse parent pattern)
├── version                     # Version number file
├── version.h.in                # Version header template
└── src/
    ├── main.c                  # Entry: init BT→I2S→AT→Shell, watchdog loop
    ├── tester_at.c             # AT client: UART1 send/recv, response parse, URC dispatch
    ├── tester_at.h             # AT client API: tester_at_init, tester_at_send, URC callback
    ├── tester_bt.c             # BT Sink: A2DP audio receive, HFP call events, phone connection
    ├── tester_bt.h             # BT Sink API: tester_bt_init, scan/connect/disconnect, event callbacks
    ├── tester_i2s.c            # I2S Master: TX (phone→AI Module), RX (AI Module→phone), bridge
    ├── tester_i2s.h            # I2S API: tester_i2s_init, write/read, config
    ├── tester_mode.c           # Mode state: track AI Module mode, auto-switch on BT events
    ├── tester_mode.h           # Mode API: tester_mode_get/set, event hooks
    └── shell_cmds.c            # All shell commands: bt, at, mode, voice, audio, btm, sys
```

**Reused from parent (shared board):**
- `apps/sunra-e-bike/boards/sunra-e-bike/` — board.c, board.h, pinmux.c, pinmux.h, Kconfig, CMakeLists.txt

**NOT included (tester doesn't need):**
- `apps/sunra-e-bike/at_service/` — this is the AI Module's AT server; tester is an AT client
- `apps/sunra-e-bike/msgs/` — ebus message handlers
- `apps/sunra-e-bike/tone/` — tone resources
- `modules/ebus/`, `modules/lschat/` — not needed
- `src/category/`, `src/framework/`, `src/server/` — not needed
- `src/middleware/` most modules — bt_manager is re-implemented locally

---

## Chunk 1: Project Scaffolding & Build

### Task 1: Create CMakeLists.txt

**Files:**
- Create: `apps/sunra-e-bike/tester/CMakeLists.txt`

- [ ] **Step 1: Write CMakeLists.txt**

```cmake
cmake_minimum_required(VERSION 3.13)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT DEFINED BOARD)
    set(BOARD "sunra-e-bike")
    message(STATUS "Using default BOARD: ${BOARD}")
endif()

# Reuse parent board definition
set(BOARD_SEARCH_PATH "${CMAKE_CURRENT_SOURCE_DIR}/../boards" CACHE PATH "Board search path" FORCE)

find_package(listenai-cmake REQUIRED HINTS $ENV{ARCS_BASE})

project(sunra-e-bike-tester)

include(version.cmake)

add_definitions(-DCONFIG_EXT_RAM)

get_filename_component(PROJECT_TOP_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../../.. ABSOLUTE)

listenai_include_directories(${CMAKE_CURRENT_SOURCE_DIR})
listenai_include_directories(${CMAKE_CURRENT_SOURCE_DIR}/src)
listenai_include_directories(${PROJECT_TOP_DIR}/src/shell)

listenai_add_executable(${PROJECT_NAME})

target_sources(
    ${PROJECT_NAME} PRIVATE
    src/main.c
    src/tester_at.c
    src/tester_bt.c
    src/tester_i2s.c
    src/tester_mode.c
    src/shell_cmds.c
)

target_link_options(${PROJECT_NAME} PRIVATE
    -Wl,--wrap,gettimeofday
    -Wl,--wrap,settimeofday
    -Wl,--wrap,time
    -Wl,--wrap,gmtime_r
)
```

- [ ] **Step 2: Commit**

```bash
git add apps/sunra-e-bike/tester/CMakeLists.txt
git commit -m "feat(tester): add CMakeLists.txt build entry"
```

---

### Task 2: Create Kconfig

**Files:**
- Create: `apps/sunra-e-bike/tester/Kconfig`

- [ ] **Step 1: Write Kconfig**

```kconfig
config APP_SUNRA_EBIKE_TESTER
    bool
    default y

# Include ARCS SDK modules (mandatory)
rsource "$LISTENAI_MODULES"
```

Note: Deliberately does NOT `select CATEGORY_EBIKE` — tester has no category dependency.

- [ ] **Step 2: Commit**

```bash
git add apps/sunra-e-bike/tester/Kconfig
git commit -m "feat(tester): add Kconfig without category dependency"
```

---

### Task 3: Create prj.conf

**Files:**
- Create: `apps/sunra-e-bike/tester/prj.conf`

This is the most critical configuration file. It strips out WiFi, cloud, algorithm, ebus, and reconfigures BT as Sink.

- [ ] **Step 1: Write prj.conf**

Reference the parent `apps/sunra-e-bike/prj.conf` and the spec Section 6 for what to keep/remove/change.

```conf
# ============================================================
# sunra-e-bike tester — 测试工装配置
# 模拟仪表屏 SOC: BT Sink + I2S Master + AT Client + Shell
# ============================================================

CONFIG_ARCS_HAL_WARNING_DISABLE=y
CONFIG_SDK_MODULE_EASYLOGGER=y
CONFIG_EASYLOGGER_LINE_BUF_SIZE=4096
CONFIG_BOOT_HART=n

CONFIG_MODULE_FREERTOS=y
CONFIG_MODULE_HEAP=y
CONFIG_LINK_OPTION_NOSYS_SPECS=y
CONFIG_FREERTOS_STATIC_ALLOCATION_ENABLE=y

CONFIG_ARCS_CP_CORE=y

# ---- Memory ----
CONFIG_MEM_CONFIG=n
CONFIG_MEM_CONFIG_USE_CUSTOM_FILE=y
CONFIG_HEAP_SIZE=0x5e00
CONFIG_PSRAM_HEAP_SIZE=0x400000
CONFIG_BACK_TRACE=y
CONFIG_DCACHE_ENABLE=y

# ---- collection-c, cJSON ----
CONFIG_SDK_MODULE_COLLECTIONS_C=y
CONFIG_CORE_SPINLOCK=n
CONFIG_CJSON=y

# ---- Shell ----
CONFIG_SDK_MODULE_LETTER_SHELL=y
CONFIG_SDK_MODULE_LETTER_SHELL_CONFIG_FILE="shell_cfg_user.h"

# ---- Log ----
CONFIG_LOG=y
CONFIG_LOG_MODE_ASYNC=n
CONFIG_EASYLOGGER_LOG_MODE_ASYNC=n
CONFIG_EASYLOGGER_USE_POSIX_TIME=y
CONFIG_SYSLOG_PRINTK_REDIRECT=y
CONFIG_SYSLOG_PRINTF_REDIRECT=n

# ---- Board ----
CONFIG_BOARDS_CHOICE_ARCS_MINI=y
CONFIG_BOARDS_CHOICE_CUSTOM=y
CONFIG_BOOT=n
CONFIG_BOOT_WITH_WATCHDOG=y
CONFIG_WATCHDOG_ENABLE=n
CONFIG_FREERTOS_FAST_FUNC_SECTION=".text"
CONFIG_ARCS_HAL_DCACHE_COHERENT=n
CONFIG_ARCS_HAL_IC_MUTEX=n
CONFIG_ARCS_HAL_WCND_GPADC_IC_MUTEX=n

# ---- GPDMA ----
CONFIG_ARCS_GPDMA_FULL_INIT=y

# ---- I2S (Master, 双向: TX 播音给 AI Module, RX 录音回传) ----
CONFIG_LISA_I2S_DEVICE=y
CONFIG_LISA_I2S1=y

# ---- UART ----
CONFIG_LISA_DEVICE=y
CONFIG_LISA_UART_DEVICE=y
CONFIG_LISA_UART0=y
CONFIG_LISA_UART1=y
# UART2 不需要（无 4G 模块）

# ---- GPIO ----
CONFIG_LISA_GPIO_DEVICE=y
CONFIG_LISA_GPIOA=y
CONFIG_LISA_GPIOB=y

# ---- Shell ----
CONFIG_LISA_SHELL=y
CONFIG_SYSLOG_UART_BACKEND=y

# ---- MAC ----
CONFIG_MAC_MANAGER=y
CONFIG_MAC_MANAGER_MAC_BY_CHIP_ID=y
CONFIG_MAC_EFUSE_ENABLE=y

# ---- NVS ----
CONFIG_ARCS_HAL_NVS=y

# ---- KV (存储配对信息) ----
CONFIG_LISA_PORTING=y
CONFIG_LISA_OS=y
CONFIG_LISA_KV=y
CONFIG_LISA_KV_TYPE_EF=y
CONFIG_SDK_MODULE_EASYFLASH=y

# ---- USB / ADB ----
CONFIG_TINY_USB=y
CONFIG_TINY_USB_USE_CUSTOM_CONFIG_FILE=y
CONFIG_TINY_USB_CONFIG_FILE="tusb_config.h"
CONFIG_TUSB_APP_CLASS=y
CONFIG_ADB_SYNC=y
CONFIG_ADB_SHELL=y
CONFIG_ADB_SHELL_BUFFER_SIZE=1024
CONFIG_ADB_PUSH_PULL_DEFAULT_ROOT="/SD:/adb/"

# ---- Disk / FS (ADB 依赖) ----
CONFIG_FILE_SYSTEM=y
CONFIG_DISK_DRIVER=y
CONFIG_DISK_DRIVER_FLASH=y
CONFIG_DISK_FLASH_START_ADDR=0xF00000
CONFIG_DISK_FLASH_MAX_RW_SIZE=4096
CONFIG_DISK_FLASH_ERASE_ALIGNMENT=4096
CONFIG_DISK_FLASH_ERASE_BLOCK_SIZE=4096
CONFIG_DISK_FLASH_SECTOR_SIZE=4096
CONFIG_DISK_FLASH_VOLUME_SIZE=1048576
CONFIG_LSFS=y
CONFIG_LSFS_FAT=y
CONFIG_FS_ENV_MEMORY_MANAGEMENT_USE_PSRAM=y

# ---- cAT AT 命令框架 ----
CONFIG_SDK_MODULE_CAT=y
CONFIG_SDK_MODULE_CAT_UNSOLICITED_BUFFER_SIZE=8
CONFIG_SDK_MODULE_CAT_UART_RX_TASK_STACK_SIZE=2048
CONFIG_SDK_MODULE_CAT_UART_RX_TASK_PRIORITY=10
CONFIG_SDK_MODULE_CAT_UART_PROC_TASK_STACK_SIZE=4096
CONFIG_SDK_MODULE_CAT_UART_PROC_TASK_PRIORITY=10

# ---- BLE (基础BLE支持) ----
CONFIG_BLE=y
CONFIG_LISA_BLUETOOTH=y

# ---- Bluetooth Classic: Sink 模式 ----
CONFIG_LISA_BLUETOOTH_CLASSIC=y
CONFIG_LISA_BLUETOOTH_CLASSIC_AUDIO=y
CONFIG_LISA_BLUETOOTH_CLASSIC_HFP=y
CONFIG_MIDDLEWARE_BT_MANAGER=n
CONFIG_LISA_BT_AUDIO_FRAMEWORK=y
CONFIG_LISA_BT_AUDIO_INTERFACE_VIRTUAL=y
CONFIG_LISA_BT_AUDIO_ADAPTER=y
CONFIG_RINGBUF=y
CONFIG_LISA_BLUETOOTH_DEVICE_NAME="ARCS_TESTER"

CONFIG_LISA_BLUETOOTH_WHITE_LIST_ADD=n
CONFIG_LISA_BLUETOOTH_RESOVLE_LIST_ADD=n

CONFIG_BT=y
CONFIG_ARCS_HAL_BT_HAL=y
CONFIG_BT_CLASSIC_ROLE_SOURCE=n
CONFIG_BT_CLASSIC_ROLE_SINK=y
CONFIG_BT_DUAL=y
CONFIG_AUDIO_CODEC_LC3=n

CONFIG_LISA_HWTIMER_DEVICE=y
CONFIG_LISA_HWTIMER_ARCS_DUAL_TIMER=y

# ============================================================
# 以下功能在测试工装中不需要，明确关闭
# ============================================================

# 不需要语音唤醒算法
# CONFIG_ACOMP is not set

# 不需要云端大模型
# CONFIG_LS_CHAT is not set
# CONFIG_SERVER_VOICE_LSCHAT is not set

# 不需要 WiFi / TCP/IP
# CONFIG_APP_NET_TYPE_WIFI is not set
# CONFIG_LWIP is not set
# CONFIG_LISA_NETWORK is not set
# CONFIG_LISA_NET is not set
# CONFIG_LISA_HTTP is not set
# CONFIG_LISA_WEBSOCKET is not set

# 不需要 mbedTLS
# CONFIG_SDK_MODULE_MBEDTLS is not set

# 不需要 ebus 消息总线
# CONFIG_EBUS is not set

# 不需要 E-bike 品类逻辑
# CONFIG_CATEGORY_EBIKE is not set


# 不需要 IPC 双核通信
# CONFIG_ARCS_HAL_LSF is not set
# CONFIG_IPC_LSF is not set
# CONFIG_ARCS_HAL_IPC is not set

# 不需要音频 ADC/DAC（音频走 I2S 和 BT，不走本地喇叭）
# CONFIG_LITE_ADC is not set
# CONFIG_LITE_DAC is not set
# CONFIG_LISA_AUDIO_DEVICE is not set

# 不需要播放器
# CONFIG_SDK_MODULE_LISA_PLAYER is not set
# CONFIG_APP_PLAYER is not set

# 不需要解码器
# CONFIG_SDK_MODULE_MP3_DECODER is not set
# CONFIG_SDK_MODULE_AAC_DECODER is not set
```

- [ ] **Step 2: Commit**

```bash
git add apps/sunra-e-bike/tester/prj.conf
git commit -m "feat(tester): add prj.conf with BT Sink config"
```

---

### Task 4: Create version and memap files

**Files:**
- Create: `apps/sunra-e-bike/tester/version`
- Create: `apps/sunra-e-bike/tester/version.h.in`
- Create: `apps/sunra-e-bike/tester/version.cmake`
- Create: `apps/sunra-e-bike/tester/memap.h`

- [ ] **Step 1: Create version file**

```yaml
major: 1
minor: 0
build: 0
```

- [ ] **Step 2: Copy version.h.in from parent**

```c
#ifndef __PROJECT_VERSION_H__
#define __PROJECT_VERSION_H__

#define PROJECT_VERSION_STR "@PROJECT_VERSION_STR@"
#define PROJECT_VERSION_COMMIT "@PROJECT_VERSION_COMMIT@"

#endif
```

- [ ] **Step 3: Copy version.cmake from parent**

Same content as `apps/sunra-e-bike/version.cmake` — no modifications needed.

- [ ] **Step 4: Copy memap.h from parent**

Same content as `apps/sunra-e-bike/memap.h` — memory layout is identical (same hardware).

- [ ] **Step 5: Commit**

```bash
git add apps/sunra-e-bike/tester/version apps/sunra-e-bike/tester/version.h.in \
        apps/sunra-e-bike/tester/version.cmake apps/sunra-e-bike/tester/memap.h
git commit -m "feat(tester): add version and memory map files"
```

---

### Task 5: Create main.c stub

**Files:**
- Create: `apps/sunra-e-bike/tester/src/main.c`

- [ ] **Step 1: Write main.c with initialization sequence**

```c
#include "tester_at.h"
#include "tester_bt.h"
#include "tester_i2s.h"
#include "tester_mode.h"

#include "FreeRTOS.h"
#include "task.h"
#include "project_version.h"

#define TAG "main"
#include "lisa_log.h"

int main(int argc, char **argv)
{
    LISA_LOGI(TAG, "sunra-e-bike tester version: %s-%s",
              PROJECT_VERSION_STR, PROJECT_VERSION_COMMIT);

    boot_watchdog_feed();

    /* 1. I2S Master 初始化 */
    tester_i2s_init();

    /* 2. AT 客户端初始化 (uart1 → AI Module) */
    tester_at_init();

    /* 3. BT Sink 初始化 (连接手机) */
    tester_bt_init();

    /* 4. 模式管理初始化 */
    tester_mode_init();

    LISA_LOGI(TAG, "Tester ready. Use shell commands to operate.");

    while (1) {
        boot_watchdog_feed();
        vTaskDelay(pdMS_TO_TICKS(100));
    }

    return 0;
}
```

- [ ] **Step 2: Create stub header files so project compiles**

Create empty stub headers and source files for all modules with minimal declarations so the project can compile. Each module will be implemented in subsequent tasks.

`tester_at.h`:
```c
#ifndef __TESTER_AT_H__
#define __TESTER_AT_H__

int tester_at_init(void);

#endif
```

`tester_bt.h`:
```c
#ifndef __TESTER_BT_H__
#define __TESTER_BT_H__

int tester_bt_init(void);

#endif
```

`tester_i2s.h`:
```c
#ifndef __TESTER_I2S_H__
#define __TESTER_I2S_H__

int tester_i2s_init(void);

#endif
```

`tester_mode.h`:
```c
#ifndef __TESTER_MODE_H__
#define __TESTER_MODE_H__

int tester_mode_init(void);

#endif
```

Stub .c files — each returns 0 from init, with a log message.

`shell_cmds.c` — empty file with just an include.

- [ ] **Step 3: First build attempt**

Run: `./build.sh -S ./apps/sunra-e-bike/tester -C`

Expected: May have build errors due to missing Kconfig dependencies or SDK module issues. Fix iteratively until compilation succeeds.

- [ ] **Step 4: Fix any build issues**

Common issues to anticipate:
- Missing Kconfig symbols that SDK expects
- Missing `shell_cfg_user.h` — may need to provide one or reference the parent's
- Board definition path issues
- Linker errors from missing SDK components

The `shell_cfg_user.h` can be found at `src/shell/shell_cfg_user.h`. Add an include path in CMakeLists.txt if needed:
```cmake
listenai_include_directories(${PROJECT_TOP_DIR}/src/shell)
```

- [ ] **Step 5: Commit working skeleton**

```bash
git add apps/sunra-e-bike/tester/src/
git commit -m "feat(tester): add compilable project skeleton with stub modules"
```

---

## Chunk 2: AT Client Module

### Task 6: Implement tester_at — AT command client over UART

**Files:**
- Create: `apps/sunra-e-bike/tester/src/tester_at.h`
- Create: `apps/sunra-e-bike/tester/src/tester_at.c`

The AT module uses cAT 框架 + `cat_uart_adapter` 管理 UART1 通讯，与被测 AI Module 的 AT 服务端协议完全匹配。

**设计思路：**
- 工装作为 AT 客户端，通过 `cat_uart_adapter` 管理 UART1 (921600 8N1)
- `cat_uart_adapter` 提供后台 RX 任务和缓冲区管理
- 发送 AT 命令：直接通过 UART 写入格式化字符串
- 接收响应：后台 RX 任务逐行读取，解析 OK/ERROR/URC
- URC（以 `+` 开头的非请求行）实时打印到 Shell 控制台
- 线程安全：mutex 保证同一时间只有一个 AT 命令在等待响应

- [ ] **Step 1: Write tester_at.h**

```c
#ifndef __TESTER_AT_H__
#define __TESTER_AT_H__

#include <stdbool.h>
#include <stdint.h>
#include "cat.h"
#include "cat_uart_adapter.h"

#ifdef __cplusplus
extern "C" {
#endif

/* AT 命令响应状态 */
typedef enum {
    AT_RESP_OK = 0,
    AT_RESP_ERROR,
    AT_RESP_TIMEOUT,
} tester_at_resp_t;

/* URC 回调: 收到以 '+' 开头的非请求响应时调用
 * @param line  完整 URC 行（如 "+BTSTATE:2,AA:BB:CC:DD:EE:FF,HeadsetName"）
 */
typedef void (*tester_at_urc_cb_t)(const char *line);

/**
 * @brief 初始化 AT 客户端（打开 UART1，使用 cAT 框架启动 RX/处理任务）
 */
int tester_at_init(void);

/**
 * @brief 发送 AT 命令并等待响应
 * @param cmd       完整命令字符串（如 "AT+MODE=0"，会自动追加 \r\n）
 * @param resp_buf  响应数据缓冲区（可为 NULL）
 * @param resp_size 缓冲区大小
 * @param timeout_ms 超时毫秒数（0 = 使用默认 5000ms）
 * @return AT_RESP_OK / AT_RESP_ERROR / AT_RESP_TIMEOUT
 */
tester_at_resp_t tester_at_send(const char *cmd, char *resp_buf,
                                 uint32_t resp_size, uint32_t timeout_ms);

/**
 * @brief 发送原始字符串并等待响应
 * @param raw  原始字符串（会自动追加 \r\n）
 */
tester_at_resp_t tester_at_send_raw(const char *raw, char *resp_buf,
                                     uint32_t resp_size, uint32_t timeout_ms);

/**
 * @brief 注册 URC 回调
 */
void tester_at_set_urc_cb(tester_at_urc_cb_t cb);

/**
 * @brief 开关 URC 打印到 Shell 控制台
 */
void tester_at_set_urc_log(bool enable);

/**
 * @brief 获取 URC 打印开关状态
 */
bool tester_at_get_urc_log(void);

#ifdef __cplusplus
}
#endif

#endif /* __TESTER_AT_H__ */
```

- [ ] **Step 2: Write tester_at.c**

```c
#include "tester_at.h"
#include "lisa_uart.h"

#include "FreeRTOS.h"
#include "task.h"
#include "semphr.h"

#include <stdio.h>
#include <string.h>

#define TAG "tester_at"
#include "lisa_log.h"

#define AT_UART_DEV     "uart1"
#define AT_BAUDRATE     921600
#define AT_DEFAULT_TIMEOUT_MS  5000
#define AT_LINE_BUF_SIZE       512
#define AT_RESP_BUF_SIZE       512

/* ======== cAT instance (用于 UART 管理) ======== */
static struct cat_object s_cat;
static cat_uart_adapter_t *s_adapter = NULL;

/* ======== State ======== */
static lisa_device_t *s_uart_dev = NULL;
static SemaphoreHandle_t s_cmd_mutex = NULL;    /* 串行化 AT 命令 */
static SemaphoreHandle_t s_resp_sem = NULL;     /* 等待响应完成 */

static tester_at_urc_cb_t s_urc_cb = NULL;
static bool s_urc_log = true;

/* 当前命令响应状态 */
static volatile tester_at_resp_t s_resp_result = AT_RESP_TIMEOUT;
static volatile bool s_waiting_response = false;
static char *s_user_resp_buf = NULL;
static uint32_t s_user_resp_size = 0;

/* ======== RX 行处理回调 ======== */

/**
 * 由 cat_uart_adapter 的 RX 任务调用，每收到完整一行数据时触发。
 * 工装作为 AT 客户端，需要解析来自 AI Module 的响应：
 * - "OK"     → 命令成功
 * - "ERROR"  → 命令失败
 * - "+XXX:..." → URC 或命令响应数据
 */
static void on_uart_line_received(const char *line, int len)
{
    if (len <= 0) return;

    LISA_LOGD(TAG, "<< %s", line);

    /* 以 '+' 开头：可能是命令响应数据或 URC */
    if (line[0] == '+') {
        /* 如果正在等待命令响应，收集到响应缓冲区 */
        if (s_waiting_response && s_user_resp_buf != NULL) {
            int copy_len = len < (int)s_user_resp_size - 1 ? len : (int)s_user_resp_size - 1;
            memcpy(s_user_resp_buf, line, copy_len);
            s_user_resp_buf[copy_len] = '\0';
        }
        /* URC 回调分发 */
        if (s_urc_cb) {
            s_urc_cb(line);
        }
        if (s_urc_log) {
            printf("[URC] %s\n", line);
        }
        return;
    }

    /* OK — 命令成功 */
    if (strcmp(line, "OK") == 0) {
        s_resp_result = AT_RESP_OK;
        s_waiting_response = false;
        xSemaphoreGive(s_resp_sem);
        return;
    }

    /* ERROR — 命令失败 */
    if (strcmp(line, "ERROR") == 0) {
        s_resp_result = AT_RESP_ERROR;
        s_waiting_response = false;
        xSemaphoreGive(s_resp_sem);
        return;
    }

    /* 其他行 */
    if (s_urc_log) {
        printf("[AT] %s\n", line);
    }
}

/* ======== UART 写入 ======== */

static int uart_send(const char *data, int len)
{
    if (s_uart_dev == NULL) return -1;
    return lisa_uart_write_sync(s_uart_dev, (const uint8_t *)data, len, 100);
}

/* ======== 内部发送实现 ======== */

static tester_at_resp_t send_and_wait(const char *cmd_str, char *resp_buf,
                                       uint32_t resp_size, uint32_t timeout_ms)
{
    if (s_uart_dev == NULL || cmd_str == NULL) {
        return AT_RESP_ERROR;
    }

    if (timeout_ms == 0) {
        timeout_ms = AT_DEFAULT_TIMEOUT_MS;
    }

    xSemaphoreTake(s_cmd_mutex, portMAX_DELAY);

    /* 设置响应上下文 */
    s_user_resp_buf = resp_buf;
    s_user_resp_size = resp_size;
    s_resp_result = AT_RESP_TIMEOUT;
    s_waiting_response = true;
    if (resp_buf && resp_size > 0) {
        resp_buf[0] = '\0';
    }

    /* 发送命令 */
    char buf[AT_LINE_BUF_SIZE];
    int len = snprintf(buf, sizeof(buf), "%s\r\n", cmd_str);
    LISA_LOGD(TAG, ">> %s", cmd_str);
    uart_send(buf, len);

    /* 等待 OK/ERROR 响应 */
    if (xSemaphoreTake(s_resp_sem, pdMS_TO_TICKS(timeout_ms)) != pdTRUE) {
        s_resp_result = AT_RESP_TIMEOUT;
        s_waiting_response = false;
        LISA_LOGW(TAG, "AT command timeout: %s", cmd_str);
    }

    s_user_resp_buf = NULL;
    s_user_resp_size = 0;

    tester_at_resp_t result = s_resp_result;
    xSemaphoreGive(s_cmd_mutex);

    return result;
}

/* ======== Public API ======== */

int tester_at_init(void)
{
    LISA_LOGI(TAG, "AT client init (uart1 @ %d, cAT framework)", AT_BAUDRATE);

    s_uart_dev = lisa_device_get(AT_UART_DEV);
    if (s_uart_dev == NULL) {
        LISA_LOGE(TAG, "Failed to get %s", AT_UART_DEV);
        return -1;
    }

    /* 使用 cat_uart_adapter 初始化 UART1
     * cat_uart_adapter 提供:
     * - UART 配置 (921600 8N1)
     * - 后台 RX 任务（读取数据并按行分割）
     * - 缓冲区管理
     */
    cat_uart_config_t uart_cfg = {
        .uart_device_name = AT_UART_DEV,
        .baudrate = AT_BAUDRATE,
    };
    s_adapter = cat_uart_adapter_init(&uart_cfg);
    if (s_adapter == NULL) {
        LISA_LOGE(TAG, "Failed to init cat_uart_adapter");
        return -1;
    }

    /* 注册行接收回调 — 当 RX 任务收到完整行时调用 on_uart_line_received
     * 注意: 如果 cat_uart_adapter 不直接支持行回调，
     * 则创建独立 RX 任务通过 lisa_uart_poll_in 逐字节读取并按行分割。
     * 具体实现取决于 cat_uart_adapter 的 API。
     */

    s_cmd_mutex = xSemaphoreCreateMutex();
    s_resp_sem = xSemaphoreCreateBinary();

    LISA_LOGI(TAG, "AT client ready");
    return 0;
}

tester_at_resp_t tester_at_send(const char *cmd, char *resp_buf,
                                 uint32_t resp_size, uint32_t timeout_ms)
{
    /* cmd 为完整命令字符串，如 "AT+MODE=0" */
    return send_and_wait(cmd, resp_buf, resp_size, timeout_ms);
}

tester_at_resp_t tester_at_send_raw(const char *raw, char *resp_buf,
                                     uint32_t resp_size, uint32_t timeout_ms)
{
    return send_and_wait(raw, resp_buf, resp_size, timeout_ms);
}

void tester_at_set_urc_cb(tester_at_urc_cb_t cb)
{
    s_urc_cb = cb;
}

void tester_at_set_urc_log(bool enable)
{
    s_urc_log = enable;
}

bool tester_at_get_urc_log(void)
{
    return s_urc_log;
}
```

- [ ] **Step 3: Build and verify**

Run: `./build.sh -S ./apps/sunra-e-bike/tester`
Expected: Compiles successfully (with stub modules for bt/i2s/mode).

- [ ] **Step 4: Commit**

```bash
git add apps/sunra-e-bike/tester/src/tester_at.c apps/sunra-e-bike/tester/src/tester_at.h
git commit -m "feat(tester): implement AT client module (UART1 send/recv/URC)"
```

---

## Chunk 3: I2S Master Module

### Task 7: Implement tester_i2s — I2S Master audio bridge

**Files:**
- Create: `apps/sunra-e-bike/tester/src/tester_i2s.h`
- Create: `apps/sunra-e-bike/tester/src/tester_i2s.c`

The I2S module runs as Master (provides BCLK/LRCK), opposite to AI Module's Slave. It bridges audio between BT and AI Module in both directions.

**Key differences from sunra-e-bike's I2S:**
- Mode: `LISA_I2S_MODE_MASTER` (not SLAVE)
- Direction: `LISA_I2S_DIRECTION_BOTH` (TX + RX)
- TX: sends BT audio (phone) → AI Module
- RX: receives AI Module audio → BT (phone HFP)

- [ ] **Step 1: Write tester_i2s.h**

```c
#ifndef __TESTER_I2S_H__
#define __TESTER_I2S_H__

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 初始化 I2S Master（默认 16kHz, 16bit, mono）
 */
int tester_i2s_init(void);

/**
 * @brief 重新配置 I2S 参数
 * @param sample_rate  采样率 (8000, 16000, 48000)
 * @param bits         位深 (16)
 * @param channels     通道数 (1)
 */
int tester_i2s_configure(int sample_rate, int bits, int channels);

/**
 * @brief 向 I2S TX 写入 PCM 数据（发给 AI Module）
 * @param data     PCM 数据指针
 * @param len      字节数
 */
int tester_i2s_write(const void *data, uint32_t len);

/**
 * @brief 从 I2S RX 读取 PCM 数据（来自 AI Module）
 * @param data     输出缓冲区指针
 * @param len      输出字节数
 * @param timeout_ms 超时
 */
int tester_i2s_read(uint8_t **data, uint32_t *len, uint32_t timeout_ms);

/**
 * @brief 获取当前 I2S 配置
 */
void tester_i2s_get_config(int *sample_rate, int *bits, int *channels);

/**
 * @brief 启动/停止 I2S
 */
int tester_i2s_start(void);
int tester_i2s_stop(void);

/**
 * @brief 查询 I2S 是否已启动
 */
bool tester_i2s_is_running(void);

#ifdef __cplusplus
}
#endif

#endif /* __TESTER_I2S_H__ */
```

- [ ] **Step 2: Write tester_i2s.c**

```c
#include "tester_i2s.h"
#include "lisa_i2s.h"

#include <string.h>
#include <stdio.h>

#define TAG "tester_i2s"
#include "lisa_log.h"

/* ======== State ======== */
static lisa_device_t *s_i2s_dev = NULL;
static bool s_started = false;
static int s_sample_rate = 16000;
static int s_bits = 16;
static int s_channels = 1;

/* ======== Helpers ======== */

static lisa_i2s_data_width_t bits_to_width(int bits)
{
    switch (bits) {
    case 16: return LISA_I2S_DATA_WIDTH_16BIT;
    case 24: return LISA_I2S_DATA_WIDTH_24BIT_HIGH;
    case 32: return LISA_I2S_DATA_WIDTH_32BIT;
    default: return LISA_I2S_DATA_WIDTH_16BIT;
    }
}

static uint32_t calc_block_size(int sample_rate, int bits, int channels)
{
    int bytes_per_sample = (bits == 16) ? 2 : 4;
    uint32_t size = (uint32_t)(sample_rate * 16 / 1000) * channels * bytes_per_sample;
    size = (size + 31) & ~31u;
    if (size < 512) {
        size = 512;
    }
    return size;
}

static void i2s_event_cb(lisa_i2s_event_t event, void *user_data)
{
    switch (event) {
    case LISA_I2S_EVENT_TX_UNDERRUN:
        LISA_LOGW(TAG, "I2S TX underrun");
        break;
    case LISA_I2S_EVENT_RX_OVERRUN:
        LISA_LOGW(TAG, "I2S RX overrun");
        break;
    case LISA_I2S_EVENT_ERROR:
        LISA_LOGE(TAG, "I2S error");
        break;
    default:
        break;
    }
}

static int apply_config(void)
{
    if (s_i2s_dev == NULL) {
        return -1;
    }

    if (s_started) {
        lisa_i2s_trigger(s_i2s_dev, LISA_I2S_DIRECTION_BOTH, LISA_I2S_CMD_STOP);
        s_started = false;
    }

    lisa_i2s_config_t config = LISA_I2S_DEFAULT_CONFIG_TX();
    config.direction = LISA_I2S_DIRECTION_BOTH;
    config.mode = LISA_I2S_MODE_MASTER;  /* 工装为 Master */
    config.sample_rate = (lisa_i2s_sample_rate_t)s_sample_rate;
    config.data_width = bits_to_width(s_bits);
    config.slot_mask = (s_channels == 2) ? LISA_I2S_SLOT_STEREO : LISA_I2S_SLOT_LEFT;
    config.block_size = calc_block_size(s_sample_rate, s_bits, s_channels);

    LISA_LOGI(TAG, "I2S configure: rate=%d bits=%d ch=%d block=%u mode=MASTER",
              s_sample_rate, s_bits, s_channels, config.block_size);

    int ret = lisa_i2s_configure(s_i2s_dev, &config);
    if (ret != 0) {
        LISA_LOGE(TAG, "I2S configure failed: %d", ret);
        return ret;
    }

    /* 预填充空 block 防止 underrun */
    static uint32_t zero_buf[512];
    memset(zero_buf, 0, sizeof(zero_buf));
    uint32_t pre_fill_cnt = config.block_size / sizeof(uint32_t);
    for (int i = 0; i < 3; i++) {
        uint32_t cnt = (pre_fill_cnt <= 512) ? pre_fill_cnt : 512;
        lisa_i2s_write(s_i2s_dev, zero_buf, cnt, 0);
    }

    ret = lisa_i2s_trigger(s_i2s_dev, LISA_I2S_DIRECTION_BOTH, LISA_I2S_CMD_START);
    if (ret != 0) {
        LISA_LOGE(TAG, "I2S start failed: %d", ret);
        return ret;
    }

    s_started = true;
    LISA_LOGI(TAG, "I2S Master started (full-duplex)");
    return 0;
}

/* ======== Public API ======== */

int tester_i2s_init(void)
{
    LISA_LOGI(TAG, "I2S Master init...");

    s_i2s_dev = lisa_device_get("i2s1");
    if (s_i2s_dev == NULL) {
        LISA_LOGE(TAG, "Failed to get i2s1");
        return -1;
    }

    lisa_i2s_set_callback(s_i2s_dev, i2s_event_cb, NULL);
    return apply_config();
}

int tester_i2s_configure(int sample_rate, int bits, int channels)
{
    if (sample_rate != 8000 && sample_rate != 16000 && sample_rate != 48000) {
        return -1;
    }
    if (bits != 16) {
        return -1;
    }
    if (channels != 1) {
        return -1;
    }
    s_sample_rate = sample_rate;
    s_bits = bits;
    s_channels = channels;
    return apply_config();
}

int tester_i2s_write(const void *data, uint32_t len)
{
    if (s_i2s_dev == NULL || !s_started) {
        return -1;
    }
    return lisa_i2s_write(s_i2s_dev, (uint32_t *)data,
                          len / sizeof(uint32_t), 10);
}

int tester_i2s_read(uint8_t **data, uint32_t *len, uint32_t timeout_ms)
{
    if (s_i2s_dev == NULL || !s_started) {
        return -1;
    }
    return lisa_i2s_read(s_i2s_dev, data, len, timeout_ms);
}

void tester_i2s_get_config(int *sample_rate, int *bits, int *channels)
{
    if (sample_rate) *sample_rate = s_sample_rate;
    if (bits) *bits = s_bits;
    if (channels) *channels = s_channels;
}

int tester_i2s_start(void)
{
    if (s_started) return 0;
    return apply_config();
}

int tester_i2s_stop(void)
{
    if (!s_started || !s_i2s_dev) return -1;
    lisa_i2s_trigger(s_i2s_dev, LISA_I2S_DIRECTION_BOTH, LISA_I2S_CMD_STOP);
    s_started = false;
    return 0;
}

bool tester_i2s_is_running(void)
{
    return s_started;
}
```

- [ ] **Step 3: Build and verify**

Run: `./build.sh -S ./apps/sunra-e-bike/tester`
Expected: Compiles successfully.

- [ ] **Step 4: Commit**

```bash
git add apps/sunra-e-bike/tester/src/tester_i2s.c apps/sunra-e-bike/tester/src/tester_i2s.h
git commit -m "feat(tester): implement I2S Master module (full-duplex bridge)"
```

---

## Chunk 4: BT Sink Module

### Task 8: Implement tester_bt — BT Sink with A2DP/HFP

**Files:**
- Create: `apps/sunra-e-bike/tester/src/tester_bt.h`
- Create: `apps/sunra-e-bike/tester/src/tester_bt.c`

The BT module manages the tester's own Bluetooth as a Sink (receives audio from phone). It uses the BT audio framework's virtual interface to receive decoded PCM and forward to I2S.

**Key design:**
- BT Sink mode: phone connects to tester as A2DP source
- A2DP audio: decoded PCM → `tester_i2s_write()` → AI Module
- HFP audio: decoded PCM → `tester_i2s_write()`, I2S RX → HFP upload
- Events (A2DP start/pause, HFP ring) → callback to tester_mode for auto-switch

- [ ] **Step 1: Write tester_bt.h**

```c
#ifndef __TESTER_BT_H__
#define __TESTER_BT_H__

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* BT Sink 连接状态 */
typedef enum {
    TESTER_BT_DISCONNECTED = 0,
    TESTER_BT_CONNECTING,
    TESTER_BT_CONNECTED,
} tester_bt_state_t;

/* BT 事件类型 */
typedef enum {
    TESTER_BT_EVT_A2DP_START = 0,   /* A2DP 开始播放 */
    TESTER_BT_EVT_A2DP_SUSPEND,     /* A2DP 暂停 */
    TESTER_BT_EVT_HFP_RING,         /* 来电 */
    TESTER_BT_EVT_HFP_HANGUP,       /* 挂断 */
    TESTER_BT_EVT_HFP_ANSWER,       /* 接听 */
    TESTER_BT_EVT_CONNECTED,        /* 手机已连接 */
    TESTER_BT_EVT_DISCONNECTED,     /* 手机已断开 */
} tester_bt_event_t;

/* 事件回调 */
typedef void (*tester_bt_event_cb_t)(tester_bt_event_t event);

/**
 * @brief 初始化 BT Sink（经典蓝牙 Sink 角色）
 */
int tester_bt_init(void);

/**
 * @brief 注册事件回调（给 tester_mode 用）
 */
void tester_bt_set_event_cb(tester_bt_event_cb_t cb);

/**
 * @brief 获取 BT 连接状态
 */
tester_bt_state_t tester_bt_get_state(void);

/**
 * @brief 获取已连接手机信息
 * @param name  输出手机名（可为 NULL）
 * @param addr  输出手机地址（可为 NULL）
 */
int tester_bt_get_phone_info(char *name, int name_size, char *addr, int addr_size);

/**
 * @brief 扫描周围设备（Sink 模式下不常用，但支持）
 */
int tester_bt_scan(int timeout_sec);

/**
 * @brief 主动连接指定设备
 */
int tester_bt_connect(const char *addr);

/**
 * @brief 断开当前手机连接
 */
int tester_bt_disconnect(void);

/**
 * @brief 获取 A2DP 是否正在播放
 */
bool tester_bt_is_a2dp_streaming(void);

/**
 * @brief 获取 HFP 是否在通话中
 */
bool tester_bt_is_hfp_active(void);

#ifdef __cplusplus
}
#endif

#endif /* __TESTER_BT_H__ */
```

- [ ] **Step 2: Write tester_bt.c**

This module registers with the BT audio framework as a Sink. When A2DP audio arrives, it's forwarded to I2S TX. When HFP call audio arrives, it's also forwarded to I2S TX. I2S RX data is sent back via HFP.

```c
#include "tester_bt.h"
#include "tester_i2s.h"

#include "lisa_bluetooth.h"
#include "bt_audio_interface_virtual.h"

#include "FreeRTOS.h"
#include "task.h"

#include <string.h>
#include <stdio.h>

#define TAG "tester_bt"
#include "lisa_log.h"

/* ======== Extern SDK functions ======== */
extern uint8_t app_bt_conn(gap_bdaddr_t addr, uint8_t type, uint16_t clk_off,
                           uint8_t page_scan_rep_mode);
extern uint8_t app_bt_disconnect(uint8_t conidx, uint8_t reason);
extern uint8_t app_bt_inq_stop(void);
extern bt_audio_error_t bt_vintf_init(void);

/* ======== State ======== */
static tester_bt_state_t s_state = TESTER_BT_DISCONNECTED;
static tester_bt_event_cb_t s_event_cb = NULL;
static bool s_a2dp_streaming = false;
static bool s_hfp_active = false;
static char s_phone_name[64] = {0};
static char s_phone_addr[18] = {0};
static uint8_t s_conidx = 0xFF;
static TimerHandle_t s_scan_timer = NULL;
static int s_scan_count = 0;

/* ======== Audio data callback ======== */

/**
 * BT 音频框架解码后的 PCM 数据回调
 * Sink 模式：手机播放的音乐/通话音频经 SBC/MSBC 解码后到达这里
 * 我们把它写到 I2S TX 发给 AI Module
 */
static void on_bt_audio_data(const void *data, uint32_t len, void *user_data)
{
    tester_i2s_write(data, len);
}

/* ======== A2DP callbacks ======== */

static void on_a2dp_open(bt_audio_format_t format)
{
    LISA_LOGI(TAG, "A2DP opened: rate=%u ch=%u bits=%u",
              format.sample_rate, format.channels, format.bits_per_sample);

    /* 根据 A2DP 音频格式调整 I2S（I2S 仅支持 8k/16k/48k） */
    int rate = (int)format.sample_rate;
    if (rate != 8000 && rate != 16000 && rate != 48000) {
        rate = 48000; /* 不支持的采样率（如 44.1k）映射到 48k */
    }
    tester_i2s_configure(rate, 16, 1);

    s_a2dp_streaming = true;
    if (s_event_cb) {
        s_event_cb(TESTER_BT_EVT_A2DP_START);
    }
}

static void on_a2dp_suspend(void)
{
    LISA_LOGI(TAG, "A2DP suspended");
    s_a2dp_streaming = false;
    if (s_event_cb) {
        s_event_cb(TESTER_BT_EVT_A2DP_SUSPEND);
    }
}

/* ======== HFP callbacks ======== */

static void on_hfp_ring(void)
{
    LISA_LOGI(TAG, "HFP incoming call");
    printf("[BT] Incoming call!\n");
    s_hfp_active = true;
    if (s_event_cb) {
        s_event_cb(TESTER_BT_EVT_HFP_RING);
    }
}

static void on_hfp_hangup(void)
{
    LISA_LOGI(TAG, "HFP call ended");
    printf("[BT] Call ended\n");
    s_hfp_active = false;
    if (s_event_cb) {
        s_event_cb(TESTER_BT_EVT_HFP_HANGUP);
    }
}

static void on_hfp_answer(void)
{
    LISA_LOGI(TAG, "HFP call answered");
    printf("[BT] Call answered\n");
    /* I2S 切到通话采样率 (8k/16k) */
    tester_i2s_configure(16000, 16, 1);
    if (s_event_cb) {
        s_event_cb(TESTER_BT_EVT_HFP_ANSWER);
    }
}

/* ======== Scan callbacks ======== */

static void scan_timer_cb(TimerHandle_t timer)
{
    app_bt_inq_stop();
    printf("[BT] Scan done, found %d devices\n", s_scan_count);
}

static void on_discovery(const lisa_bt_discovery_info_t *info)
{
    if (!info) return;
    s_scan_count++;
    char addr[18];
    snprintf(addr, sizeof(addr), "%02X:%02X:%02X:%02X:%02X:%02X",
             info->addr.addr[0], info->addr.addr[1], info->addr.addr[2],
             info->addr.addr[3], info->addr.addr[4], info->addr.addr[5]);
    printf("[BT] Found[%d]: %.*s %s rssi=%d\n",
           s_scan_count, info->name_len, info->name, addr, info->rssi);
}

/* ======== BT Classic 连接/断连回调 ======== */

static void on_bt_connected(uint8_t conidx, uint16_t conhdl, const gap_bdaddr_t *peer_addr)
{
    s_conidx = conidx;
    s_state = TESTER_BT_CONNECTED;

    /* 格式化地址 */
    snprintf(s_phone_addr, sizeof(s_phone_addr),
             "%02X:%02X:%02X:%02X:%02X:%02X",
             peer_addr->addr[0], peer_addr->addr[1], peer_addr->addr[2],
             peer_addr->addr[3], peer_addr->addr[4], peer_addr->addr[5]);

    LISA_LOGI(TAG, "Phone connected: %s", s_phone_addr);
    printf("[BT] Phone connected: %s\n", s_phone_addr);

    if (s_event_cb) {
        s_event_cb(TESTER_BT_EVT_CONNECTED);
    }
}

static void on_bt_disconnected(uint8_t conidx, uint16_t conhdl, uint16_t reason)
{
    if (conidx != s_conidx) return;

    LISA_LOGI(TAG, "Phone disconnected: %s reason=0x%02x", s_phone_addr, reason);
    printf("[BT] Phone disconnected: %s\n", s_phone_addr);

    s_state = TESTER_BT_DISCONNECTED;
    s_conidx = 0xFF;
    s_a2dp_streaming = false;
    s_hfp_active = false;
    s_phone_name[0] = '\0';
    s_phone_addr[0] = '\0';

    if (s_event_cb) {
        s_event_cb(TESTER_BT_EVT_DISCONNECTED);
    }
}

/* ======== Public API ======== */

int tester_bt_init(void)
{
    LISA_LOGI(TAG, "BT Sink init...");

    /* 注册连接/断连回调 */
    lisa_bt_classic_register_conn_cb(on_bt_connected);
    lisa_bt_classic_register_disc_cb(on_bt_disconnected);

    /* 注册设备发现回调 */
    lisa_bluetooth_register_discovery_callback(on_discovery);

    /* 创建扫描超时定时器 */
    s_scan_timer = xTimerCreate("bt_scan", pdMS_TO_TICKS(10000), pdFALSE, NULL, scan_timer_cb);

    /* 初始化虚拟音频接口 */
    bt_vintf_init();

    /* 打开 A2DP Sink 配置
     * Note: Sink 模式下的 API 调用方式可能与 Source 不同，
     * 需要在编译时根据实际 SDK Sink API 调整。
     * 如果 SDK 提供独立的 bt_sink_init()，则使用它代替 vintf_profile_open()。
     */
    vintf_open_info_t info = {
        .type = VINTF_PROFILE_PLAYBACK,
        .open_complete_callback = on_a2dp_open,
        .audio_data_callback = on_bt_audio_data,
        .user_data = NULL,
    };
    vintf_profile_open(&info);

    /* TODO: 注册 HFP 回调 (on_hfp_ring, on_hfp_hangup, on_hfp_answer)
     * 具体 API 取决于 SDK 的 HFP Sink/AG 回调注册机制。
     * 常见模式:
     *   lisa_bt_hfp_register_ring_cb(on_hfp_ring);
     *   lisa_bt_hfp_register_hangup_cb(on_hfp_hangup);
     *   lisa_bt_hfp_register_answer_cb(on_hfp_answer);
     * 或通过统一的 HFP event callback 分发。
     * 编译时查找 arcs-sdk 中 lisa_bluetooth_classic_hfp 相关头文件确定实际 API。
     */

    LISA_LOGI(TAG, "BT Sink ready, device name: ARCS_TESTER");
    printf("[BT] Tester BT Sink ready. Phone can connect now.\n");
    return 0;
}

void tester_bt_set_event_cb(tester_bt_event_cb_t cb)
{
    s_event_cb = cb;
}

tester_bt_state_t tester_bt_get_state(void)
{
    return s_state;
}

int tester_bt_get_phone_info(char *name, int name_size, char *addr, int addr_size)
{
    if (s_state != TESTER_BT_CONNECTED) {
        return -1;
    }
    if (name && name_size > 0) {
        strncpy(name, s_phone_name, name_size - 1);
        name[name_size - 1] = '\0';
    }
    if (addr && addr_size > 0) {
        strncpy(addr, s_phone_addr, addr_size - 1);
        addr[addr_size - 1] = '\0';
    }
    return 0;
}

int tester_bt_scan(int timeout_sec)
{
    if (timeout_sec < 1 || timeout_sec > 30) {
        return -1;
    }
    s_scan_count = 0;
    xTimerChangePeriod(s_scan_timer, pdMS_TO_TICKS(timeout_sec * 1000), 0);
    xTimerStart(s_scan_timer, 0);
    int ret = lisa_bluetooth_inquiry_start(GAPM_DISC_TYPE_GEN_DISC, 20);
    if (ret == 0) {
        LISA_LOGE(TAG, "inquiry_start failed");
        xTimerStop(s_scan_timer, 0);
        return -1;
    }
    return 0;
}

int tester_bt_connect(const char *addr)
{
    if (!addr) return -1;
    if (s_state != TESTER_BT_DISCONNECTED) {
        printf("[BT] Already connected or connecting\n");
        return -1;
    }
    /* 在已发现设备列表中查找 */
    uint8_t target[6];
    unsigned int a[6];
    if (sscanf(addr, "%02X:%02X:%02X:%02X:%02X:%02X",
               &a[0], &a[1], &a[2], &a[3], &a[4], &a[5]) != 6) {
        printf("[BT] Invalid address: %s\n", addr);
        return -1;
    }
    for (int i = 0; i < 6; i++) target[i] = (uint8_t)a[i];

    const lisa_bt_discovery_info_t *list = NULL;
    uint8_t count = 0;
    lisa_bluetooth_get_discovered_devices(&list, &count);
    for (int i = 0; i < count; i++) {
        if (memcmp(list[i].addr.addr, target, 6) == 0) {
            s_state = TESTER_BT_CONNECTING;
            printf("[BT] Connecting to %s...\n", addr);
            app_bt_inq_stop();
            app_bt_conn(list[i].addr, 2, list[i].clk_off, 0);
            return 0;
        }
    }
    printf("[BT] Device %s not found in scan results\n", addr);
    return -1;
}

int tester_bt_disconnect(void)
{
    if (s_state != TESTER_BT_CONNECTED) {
        return -1;
    }
    app_bt_disconnect(s_conidx, 0x13);
    return 0;
}

bool tester_bt_is_a2dp_streaming(void)
{
    return s_a2dp_streaming;
}

bool tester_bt_is_hfp_active(void)
{
    return s_hfp_active;
}
```

> **Note:** The BT Sink audio callback flow depends on the SDK's Sink implementation. The `vintf_profile_open` with `VINTF_PROFILE_PLAYBACK` and `audio_data_callback` may need adjustment based on actual SDK Sink API behavior. If the SDK provides `bt_sink_init()` separately, call that instead. This code should be treated as the reference architecture — adjust API calls during build.

- [ ] **Step 3: Build and verify**

Run: `./build.sh -S ./apps/sunra-e-bike/tester`
Expected: Compiles. If BT Sink API differs from Source API, fix during this step.

- [ ] **Step 4: Commit**

```bash
git add apps/sunra-e-bike/tester/src/tester_bt.c apps/sunra-e-bike/tester/src/tester_bt.h
git commit -m "feat(tester): implement BT Sink module (A2DP/HFP → I2S bridge)"
```

---

## Chunk 5: Mode Manager & Shell Commands

### Task 9: Implement tester_mode — mode state machine

**Files:**
- Create: `apps/sunra-e-bike/tester/src/tester_mode.h`
- Create: `apps/sunra-e-bike/tester/src/tester_mode.c`

The mode manager tracks the AI Module's current work mode and automatically switches modes based on BT events (e.g., HFP ring → switch to call mode).

- [ ] **Step 1: Write tester_mode.h**

```c
#ifndef __TESTER_MODE_H__
#define __TESTER_MODE_H__

#ifdef __cplusplus
extern "C" {
#endif

/* 工作模式（匹配 AI Module 的 AT+MODE 定义） */
typedef enum {
    TESTER_MODE_VOICE = 0,
    TESTER_MODE_MUSIC = 1,
    TESTER_MODE_CALL = 2,
    TESTER_MODE_UPGRADE = 3,
    TESTER_MODE_FACTORY = 4,
} tester_mode_t;

/**
 * @brief 初始化模式管理（注册 BT 事件回调）
 */
int tester_mode_init(void);

/**
 * @brief 获取当前记录的 AI Module 模式
 */
tester_mode_t tester_mode_get(void);

/**
 * @brief 设置 AI Module 模式（发送 AT+MODE=<mode>）
 */
int tester_mode_set(tester_mode_t mode);

#ifdef __cplusplus
}
#endif

#endif /* __TESTER_MODE_H__ */
```

- [ ] **Step 2: Write tester_mode.c**

```c
#include "tester_mode.h"
#include "tester_at.h"
#include "tester_bt.h"

#include <stdio.h>

#define TAG "tester_mode"
#include "lisa_log.h"

static tester_mode_t s_current_mode = TESTER_MODE_VOICE;
static tester_mode_t s_pre_call_mode = TESTER_MODE_VOICE; /* 来电前的模式 */

static const char *mode_name(tester_mode_t m)
{
    switch (m) {
    case TESTER_MODE_VOICE: return "voice";
    case TESTER_MODE_MUSIC: return "music";
    case TESTER_MODE_CALL: return "call";
    case TESTER_MODE_UPGRADE: return "upgrade";
    case TESTER_MODE_FACTORY: return "factory";
    default: return "unknown";
    }
}

/* ======== BT 事件处理 ======== */

static void on_bt_event(tester_bt_event_t event)
{
    switch (event) {
    case TESTER_BT_EVT_A2DP_START:
        LISA_LOGI(TAG, "A2DP start → send AT+BTPLAY=1");
        tester_at_send("+BTPLAY=1", NULL, 0, 0);
        break;

    case TESTER_BT_EVT_A2DP_SUSPEND:
        LISA_LOGI(TAG, "A2DP suspend → send AT+BTPLAY=2");
        tester_at_send("+BTPLAY=2", NULL, 0, 0);
        break;

    case TESTER_BT_EVT_HFP_RING:
        LISA_LOGI(TAG, "HFP ring → save mode(%s), switch to call",
                  mode_name(s_current_mode));
        printf("[MODE] Incoming call! Switching to call mode.\n");
        s_pre_call_mode = s_current_mode;
        tester_mode_set(TESTER_MODE_CALL);
        break;

    case TESTER_BT_EVT_HFP_HANGUP:
        LISA_LOGI(TAG, "HFP hangup → restore mode(%s)", mode_name(s_pre_call_mode));
        printf("[MODE] Call ended. Restoring %s mode.\n", mode_name(s_pre_call_mode));
        tester_mode_set(s_pre_call_mode);
        break;

    default:
        break;
    }
}

/* ======== Public API ======== */

int tester_mode_init(void)
{
    LISA_LOGI(TAG, "Mode manager init");
    tester_bt_set_event_cb(on_bt_event);
    return 0;
}

tester_mode_t tester_mode_get(void)
{
    return s_current_mode;
}

int tester_mode_set(tester_mode_t mode)
{
    char cmd[32];
    snprintf(cmd, sizeof(cmd), "+MODE=%d", (int)mode);

    LISA_LOGI(TAG, "Set mode: %s (%d)", mode_name(mode), mode);

    tester_at_resp_t resp = tester_at_send(cmd, NULL, 0, 0);
    if (resp == AT_RESP_OK) {
        s_current_mode = mode;
        printf("[MODE] Switched to %s mode\n", mode_name(mode));
        return 0;
    }

    LISA_LOGE(TAG, "Mode switch failed: %d", resp);
    printf("[MODE] Switch failed!\n");
    return -1;
}
```

- [ ] **Step 3: Commit**

```bash
git add apps/sunra-e-bike/tester/src/tester_mode.c apps/sunra-e-bike/tester/src/tester_mode.h
git commit -m "feat(tester): implement mode manager (auto-switch on BT events)"
```

---

### Task 10: Implement shell_cmds — all shell commands

**Files:**
- Create: `apps/sunra-e-bike/tester/src/shell_cmds.c`

All shell commands from spec Section 4: bt, at, mode, voice, audio, btm, sys.

- [ ] **Step 1: Write shell_cmds.c**

```c
#include "shell.h"
#include "tester_at.h"
#include "tester_bt.h"
#include "tester_i2s.h"
#include "tester_mode.h"
#include "project_version.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TAG "shell"
#include "lisa_log.h"

/* ================================================================
 * bt — 控制工装自身蓝牙（Sink，连手机）
 * ================================================================ */

static int cmd_bt(int argc, char **argv)
{
    if (argc < 2) {
        printf("Usage: bt <scan|connect|disconnect|info|status>\n");
        return 0;
    }

    if (strcmp(argv[1], "scan") == 0) {
        /* BT Sink 模式下扫描不常用（通常由手机主动连接工装），但保留此功能 */
        int timeout = (argc >= 3) ? atoi(argv[2]) : 10;
        printf("Scanning for %ds... (Note: In Sink mode, phone connects to tester)\n", timeout);
        tester_bt_scan(timeout);
    } else if (strcmp(argv[1], "connect") == 0) {
        if (argc < 3) {
            printf("Usage: bt connect <addr>\n");
            return 0;
        }
        tester_bt_connect(argv[2]);
    } else if (strcmp(argv[1], "disconnect") == 0) {
        tester_bt_disconnect();
        printf("Disconnecting...\n");
    } else if (strcmp(argv[1], "info") == 0) {
        char name[64], addr[18];
        if (tester_bt_get_phone_info(name, sizeof(name), addr, sizeof(addr)) == 0) {
            printf("Phone: %s [%s]\n", name, addr);
        } else {
            printf("No phone connected\n");
        }
    } else if (strcmp(argv[1], "status") == 0) {
        tester_bt_state_t state = tester_bt_get_state();
        const char *s = (state == TESTER_BT_CONNECTED) ? "connected" :
                        (state == TESTER_BT_CONNECTING) ? "connecting" : "disconnected";
        printf("BT state: %s\n", s);
        printf("A2DP: %s\n", tester_bt_is_a2dp_streaming() ? "streaming" : "idle");
        printf("HFP: %s\n", tester_bt_is_hfp_active() ? "active" : "idle");
    } else {
        printf("Unknown: bt %s\n", argv[1]);
    }
    return 0;
}

SHELL_EXPORT_CMD(SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) |
                 SHELL_CMD_DISABLE_RETURN,
                 bt, cmd_bt, Tester BT Sink commands);

/* ================================================================
 * at — AT 透传命令
 * ================================================================ */

static int cmd_at(int argc, char **argv)
{
    if (argc < 2) {
        printf("Usage:\n");
        printf("  at send <raw_cmd>   Send raw AT command\n");
        printf("  at log [on|off]     Toggle URC logging\n");
        return 0;
    }

    if (strcmp(argv[1], "send") == 0) {
        if (argc < 3) {
            printf("Usage: at send <command>  (e.g. at send AT+MODE?)\n");
            return 0;
        }
        /* 拼接所有参数作为完整命令 */
        char cmd[256];
        int pos = 0;
        for (int i = 2; i < argc && pos < (int)sizeof(cmd) - 1; i++) {
            if (i > 2) cmd[pos++] = ' ';
            int len = strlen(argv[i]);
            if (pos + len >= (int)sizeof(cmd) - 1) break;
            memcpy(cmd + pos, argv[i], len);
            pos += len;
        }
        cmd[pos] = '\0';

        /* 如果用户输入了 AT 前缀，去掉它（tester_at_send 会自动加） */
        const char *at_cmd = cmd;
        if (strncmp(cmd, "AT", 2) == 0) {
            at_cmd = cmd + 2;
        }

        char resp[256] = {0};
        tester_at_resp_t ret = tester_at_send(at_cmd, resp, sizeof(resp), 0);
        if (resp[0]) {
            printf("Response: %s\n", resp);
        }
        printf("Result: %s\n", ret == AT_RESP_OK ? "OK" :
               ret == AT_RESP_ERROR ? "ERROR" : "TIMEOUT");
    } else if (strcmp(argv[1], "log") == 0) {
        if (argc >= 3) {
            bool enable = (strcmp(argv[2], "on") == 0);
            tester_at_set_urc_log(enable);
        }
        printf("URC log: %s\n", tester_at_get_urc_log() ? "on" : "off");
    } else {
        printf("Unknown: at %s\n", argv[1]);
    }
    return 0;
}

SHELL_EXPORT_CMD(SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) |
                 SHELL_CMD_DISABLE_RETURN,
                 at, cmd_at, AT passthrough commands);

/* ================================================================
 * mode — 模式快捷命令
 * ================================================================ */

static int cmd_mode(int argc, char **argv)
{
    if (argc < 2) {
        printf("Usage: mode <get|voice|music|call>\n");
        return 0;
    }

    if (strcmp(argv[1], "get") == 0) {
        char resp[64] = {0};
        tester_at_resp_t ret = tester_at_send("+MODE?", resp, sizeof(resp), 0);
        if (ret == AT_RESP_OK) {
            printf("Mode: %s\n", resp);
        } else {
            printf("Query failed\n");
        }
    } else if (strcmp(argv[1], "voice") == 0) {
        tester_mode_set(TESTER_MODE_VOICE);
    } else if (strcmp(argv[1], "music") == 0) {
        tester_mode_set(TESTER_MODE_MUSIC);
    } else if (strcmp(argv[1], "call") == 0) {
        tester_mode_set(TESTER_MODE_CALL);
    } else {
        printf("Unknown: mode %s\n", argv[1]);
    }
    return 0;
}

SHELL_EXPORT_CMD(SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) |
                 SHELL_CMD_DISABLE_RETURN,
                 mode, cmd_mode, Mode control shortcuts);

/* ================================================================
 * voice — 语音交互快捷命令
 * ================================================================ */

static int cmd_voice(int argc, char **argv)
{
    if (argc < 2) {
        printf("Usage: voice <init|start|stop|erm|mode>\n");
        return 0;
    }

    tester_at_resp_t ret;
    if (strcmp(argv[1], "init") == 0) {
        /* voice init [user] [vehicle] */
        char cmd[128];
        if (argc >= 4) {
            snprintf(cmd, sizeof(cmd), "+VOICEINIT=%s,%s", argv[2], argv[3]);
        } else {
            snprintf(cmd, sizeof(cmd), "+VOICEINIT");
        }
        ret = tester_at_send(cmd, NULL, 0, 0);
        printf("VOICEINIT: %s\n", ret == AT_RESP_OK ? "OK" : "FAIL");
    } else if (strcmp(argv[1], "start") == 0) {
        ret = tester_at_send("+VOICESTART", NULL, 0, 0);
        printf("VOICESTART: %s\n", ret == AT_RESP_OK ? "OK" : "FAIL");
    } else if (strcmp(argv[1], "stop") == 0) {
        ret = tester_at_send("+VOICESTOP", NULL, 0, 0);
        printf("VOICESTOP: %s\n", ret == AT_RESP_OK ? "OK" : "FAIL");
    } else if (strcmp(argv[1], "erm") == 0) {
        ret = tester_at_send("+VOICEERM", NULL, 0, 0);
        printf("VOICEERM: %s\n", ret == AT_RESP_OK ? "OK" : "FAIL");
    } else if (strcmp(argv[1], "mode") == 0) {
        if (argc < 3) {
            printf("Usage: voice mode <0|1>\n");
            return 0;
        }
        char cmd[32];
        snprintf(cmd, sizeof(cmd), "+VOICEMODE=%s", argv[2]);
        ret = tester_at_send(cmd, NULL, 0, 0);
        printf("VOICEMODE: %s\n", ret == AT_RESP_OK ? "OK" : "FAIL");
    } else {
        printf("Unknown: voice %s\n", argv[1]);
    }
    return 0;
}

SHELL_EXPORT_CMD(SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) |
                 SHELL_CMD_DISABLE_RETURN,
                 voice, cmd_voice, Voice interaction shortcuts);

/* ================================================================
 * audio — 音频控制命令
 * ================================================================ */

static int cmd_audio(int argc, char **argv)
{
    if (argc < 2) {
        printf("Usage: audio <i2s|volume|gain|micgain|play|loopback>\n");
        return 0;
    }

    tester_at_resp_t ret;
    char cmd[64], resp[128] = {0};

    if (strcmp(argv[1], "i2s") == 0) {
        if (argc >= 5) {
            snprintf(cmd, sizeof(cmd), "+I2SCFG=%s,%s,%s", argv[2], argv[3], argv[4]);
            ret = tester_at_send(cmd, NULL, 0, 0);
            printf("I2SCFG: %s\n", ret == AT_RESP_OK ? "OK" : "FAIL");
            /* 同步本地 I2S 配置 */
            if (ret == AT_RESP_OK) {
                tester_i2s_configure(atoi(argv[2]), atoi(argv[3]), atoi(argv[4]));
            }
        } else {
            ret = tester_at_send("+I2SCFG?", resp, sizeof(resp), 0);
            if (ret == AT_RESP_OK) {
                printf("I2S config: %s\n", resp);
            }
            int rate, bits, ch;
            tester_i2s_get_config(&rate, &bits, &ch);
            printf("Local I2S: rate=%d bits=%d ch=%d running=%s\n",
                   rate, bits, ch, tester_i2s_is_running() ? "yes" : "no");
        }
    } else if (strcmp(argv[1], "volume") == 0) {
        if (argc >= 3) {
            snprintf(cmd, sizeof(cmd), "+VOLUME=%s", argv[2]);
            ret = tester_at_send(cmd, NULL, 0, 0);
            printf("VOLUME: %s\n", ret == AT_RESP_OK ? "OK" : "FAIL");
        } else {
            ret = tester_at_send("+VOLUME?", resp, sizeof(resp), 0);
            printf("Volume: %s\n", ret == AT_RESP_OK ? resp : "query failed");
        }
    } else if (strcmp(argv[1], "gain") == 0) {
        if (argc >= 4) {
            snprintf(cmd, sizeof(cmd), "+DEVVOLGAIN=%s,%s", argv[2], argv[3]);
            ret = tester_at_send(cmd, NULL, 0, 0);
            printf("DEVVOLGAIN: %s\n", ret == AT_RESP_OK ? "OK" : "FAIL");
        } else {
            ret = tester_at_send("+DEVVOLGAIN?", resp, sizeof(resp), 0);
            printf("Gain: %s\n", ret == AT_RESP_OK ? resp : "query failed");
        }
    } else if (strcmp(argv[1], "micgain") == 0) {
        if (argc >= 4) {
            snprintf(cmd, sizeof(cmd), "+DEVMICGAIN=%s,%s", argv[2], argv[3]);
            ret = tester_at_send(cmd, NULL, 0, 0);
            printf("DEVMICGAIN: %s\n", ret == AT_RESP_OK ? "OK" : "FAIL");
        } else {
            ret = tester_at_send("+DEVMICGAIN?", resp, sizeof(resp), 0);
            printf("MicGain: %s\n", ret == AT_RESP_OK ? resp : "query failed");
        }
    } else if (strcmp(argv[1], "play") == 0) {
        if (argc >= 3) {
            snprintf(cmd, sizeof(cmd), "+BTPLAY=%s", argv[2]);
            ret = tester_at_send(cmd, NULL, 0, 0);
            printf("BTPLAY: %s\n", ret == AT_RESP_OK ? "OK" : "FAIL");
        } else {
            printf("Usage: audio play <0|1|2>\n");
        }
    } else if (strcmp(argv[1], "loopback") == 0) {
        /* P1 功能，暂不实现 */
        printf("Loopback: not implemented yet\n");
    } else {
        printf("Unknown: audio %s\n", argv[1]);
    }
    return 0;
}

SHELL_EXPORT_CMD(SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) |
                 SHELL_CMD_DISABLE_RETURN,
                 audio, cmd_audio, Audio control commands);

/* ================================================================
 * btm — 操作 AI Module 的蓝牙（通过 AT 命令）
 * ================================================================ */

static int cmd_btm(int argc, char **argv)
{
    if (argc < 2) {
        printf("Usage: btm <scan|connect|disconnect|info>\n");
        return 0;
    }

    tester_at_resp_t ret;
    char cmd[64], resp[256] = {0};

    if (strcmp(argv[1], "scan") == 0) {
        int timeout = (argc >= 3) ? atoi(argv[2]) : 10;
        snprintf(cmd, sizeof(cmd), "+BTSCAN=%d", timeout);
        ret = tester_at_send(cmd, NULL, 0, 0);
        printf("BTSCAN(%ds): %s\n", timeout, ret == AT_RESP_OK ? "OK" : "FAIL");
    } else if (strcmp(argv[1], "connect") == 0) {
        if (argc < 3) {
            printf("Usage: btm connect <addr>\n");
            return 0;
        }
        snprintf(cmd, sizeof(cmd), "+BTCONN=%s", argv[2]);
        ret = tester_at_send(cmd, NULL, 0, 0);
        printf("BTCONN: %s\n", ret == AT_RESP_OK ? "OK" : "FAIL");
    } else if (strcmp(argv[1], "disconnect") == 0) {
        ret = tester_at_send("+BTDISCONN", NULL, 0, 0);
        printf("BTDISCONN: %s\n", ret == AT_RESP_OK ? "OK" : "FAIL");
    } else if (strcmp(argv[1], "info") == 0) {
        ret = tester_at_send("+BTINFO?", resp, sizeof(resp), 0);
        printf("BT Info: %s\n", ret == AT_RESP_OK ? resp : "query failed");
    } else {
        printf("Unknown: btm %s\n", argv[1]);
    }
    return 0;
}

SHELL_EXPORT_CMD(SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) |
                 SHELL_CMD_DISABLE_RETURN,
                 btm, cmd_btm, AI Module BT management via AT);

/* ================================================================
 * sys — 系统命令
 * ================================================================ */

static int cmd_sys(int argc, char **argv)
{
    if (argc < 2) {
        printf("Usage: sys <status|version>\n");
        return 0;
    }

    if (strcmp(argv[1], "status") == 0) {
        /* BT 状态 */
        tester_bt_state_t bt_state = tester_bt_get_state();
        printf("=== Tester Status ===\n");
        printf("BT: %s\n",
               bt_state == TESTER_BT_CONNECTED ? "phone connected" :
               bt_state == TESTER_BT_CONNECTING ? "connecting" : "disconnected");
        printf("A2DP: %s\n", tester_bt_is_a2dp_streaming() ? "streaming" : "idle");
        printf("HFP: %s\n", tester_bt_is_hfp_active() ? "active" : "idle");

        /* I2S 状态 */
        int rate, bits, ch;
        tester_i2s_get_config(&rate, &bits, &ch);
        printf("I2S: rate=%d bits=%d ch=%d %s\n",
               rate, bits, ch, tester_i2s_is_running() ? "running" : "stopped");

        /* AI Module 模式 */
        printf("AI Module mode: %d\n", (int)tester_mode_get());

    } else if (strcmp(argv[1], "version") == 0) {
        printf("Tester: %s-%s\n", PROJECT_VERSION_STR, PROJECT_VERSION_COMMIT);

        char resp[128] = {0};
        tester_at_resp_t ret = tester_at_send("+OTAVER?", resp, sizeof(resp), 0);
        if (ret == AT_RESP_OK) {
            printf("AI Module: %s\n", resp);
        } else {
            printf("AI Module: query failed\n");
        }
    } else {
        printf("Unknown: sys %s\n", argv[1]);
    }
    return 0;
}

SHELL_EXPORT_CMD(SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) |
                 SHELL_CMD_DISABLE_RETURN,
                 sys, cmd_sys, System status and version);
```

- [ ] **Step 2: Build and verify**

Run: `./build.sh -S ./apps/sunra-e-bike/tester`
Expected: Compiles successfully with all modules.

- [ ] **Step 3: Commit**

```bash
git add apps/sunra-e-bike/tester/src/shell_cmds.c
git commit -m "feat(tester): implement all shell commands (bt/at/mode/voice/audio/btm/sys)"
```

---

## Chunk 6: Integration & Build Verification

### Task 11: Full build, fix all compilation issues

**Files:**
- Modify: Any files from previous tasks as needed

- [ ] **Step 1: Clean build**

Run: `./build.sh -S ./apps/sunra-e-bike/tester -C -v`

This is the first clean build with all modules. Expect issues with:
- Missing SDK headers or symbols
- BT Sink API differences (may need `bt_sink_init()` instead of `bt_vintf_init()`)
- Kconfig dependency conflicts
- Missing `shell_cfg_user.h` include path
- Linker errors from unused middleware symbols

- [ ] **Step 2: Fix each error iteratively**

Common fixes:
1. **Missing headers**: Add `listenai_include_directories()` in CMakeLists.txt
2. **BT Sink API**: Check `arcs-sdk/components/lisa_bt_audio_framework/bt_sink/` for actual API and adapt `tester_bt.c`
3. **Kconfig**: Add missing dependencies to prj.conf
4. **UART config struct**: Adjust `lisa_uart_config_t` field names to match SDK version
5. **I2S Master**: Verify `LISA_I2S_MODE_MASTER` enum value exists

- [ ] **Step 3: Verify binary size is reasonable**

Run: `ls -la build/sunra-e-bike-tester.bin`
Expected: Much smaller than sunra-e-bike.bin (no WiFi, cloud, algorithm).

- [ ] **Step 4: Final commit**

```bash
git add -u
git commit -m "fix(tester): resolve all compilation issues for clean build"
```

---

### Task 12: Verify build command works as documented

- [ ] **Step 1: Verify the documented build command**

Run: `./build.sh -S ./apps/sunra-e-bike/tester`
Expected: Clean exit, binary produced.

- [ ] **Step 2: Commit all remaining changes**

```bash
git add apps/sunra-e-bike/tester/
git commit -m "feat(tester): complete test fixture firmware v1.0"
```

---

## Summary

| Task | Module | Description |
|------|--------|-------------|
| 1-5 | Scaffolding | CMakeLists, Kconfig, prj.conf, version, main.c stubs |
| 6 | tester_at | AT client: UART1 send/recv, response parse, URC dispatch |
| 7 | tester_i2s | I2S Master: full-duplex bridge (BT ↔ AI Module) |
| 8 | tester_bt | BT Sink: A2DP/HFP receive, audio → I2S, events |
| 9 | tester_mode | Mode state machine: auto-switch on BT events |
| 10 | shell_cmds | All 7 shell command groups |
| 11-12 | Integration | Build verification, fix issues |

**Testing approach:** Since this is embedded firmware without a host-side test harness, verification is through compilation + manual hardware testing per the spec's Section 7 test scenarios.
