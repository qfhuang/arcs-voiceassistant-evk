# PDK 命名彻底重构实施计划

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** 将消息框架和播放器框架从 voice_* 命名彻底重构为 pdk_* 命名，不保留兼容层

**Architecture:**
- 消息框架：voice_msg_* → pdk_msg_*，PDK_MSG_* → PDK_MSG_*，PDK_DOMAIN_* → PDK_DOMAIN_*
- 播放器框架：pdk_player_* → pdk_player_*
- 涉及约 60+ 个源文件和应用文件的全面重构

**Tech Stack:** C (C99/C11), CMake, Kconfig

**Scope:**
- 核心框架文件：src/framework/
- 品类通用代码：src/category/comm/
- 品类实现：src/category/{evb,yuba,ebike}/
- 系统服务：src/system/, src/server/, src/middleware/
- 应用代码：apps/{arcs-evb,aopu-yuba,sunra-e-bike,scanpen}/
- 文档更新：docs/, CLAUDE.md, README.MD

---

## 阶段 1：核心框架重构

### Task 1: 重命名消息框架头文件

**Files:**
- Rename: `src/framework/pdk_msg.h` → `src/framework/pdk_msg.h`
- Rename: `src/framework/voice_msg_structure.h` → `src/framework/pdk_msg_structure.h`
- Modify: `src/framework/pdk_msg.h` (更新所有命名)

- [ ] **Step 1: 备份当前文件**

```bash
cd src/framework
cp pdk_msg.h pdk_msg.h.bak
cp voice_msg_structure.h voice_msg_structure.h.bak
```

- [ ] **Step 2: 重命名文件**

```bash
git mv pdk_msg.h pdk_msg.h
git mv voice_msg_structure.h pdk_msg_structure.h
```

- [ ] **Step 3: 更新 pdk_msg_structure.h 中的类型定义**

在 `src/framework/pdk_msg_structure.h` 中替换：
- `voice_msg_cloud_mcp_context_t` → `pdk_msg_cloud_mcp_context_t`
- `voice_msg_cloud_recognized_command_t` → `pdk_msg_cloud_recognized_command_t`
- `voice_msg_cloud_recognition_cmd_timer_t` → `pdk_msg_cloud_recognition_cmd_timer_t`

```c
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct{
    char id[40];
    char name[64];
}pdk_msg_cloud_mcp_context_t;

typedef struct{
    pdk_msg_cloud_mcp_context_t context;
    char command[64];
}pdk_msg_cloud_recognized_command_t;

typedef struct{
    pdk_msg_cloud_mcp_context_t context;
    char cmd[64];
    char time[32];
}pdk_msg_cloud_recognition_cmd_timer_t;

#ifdef __cplusplus
}
#endif
```

- [ ] **Step 4: 更新 pdk_msg.h 头文件保护宏**

```c
#ifndef __PDK_MSG_H__
#define __PDK_MSG_H__

#include <stdint.h>
#include "pdk_msg_structure.h"
```

- [ ] **Step 5: 更新消息域枚举**

```c
/* Domain */
enum {
    PDK_DOMAIN_APPLICATION = 0, /* 由应用程序自行定义 */
    PDK_DOMAIN_SYSTEM,
    PDK_DOMAIN_INVOKE,
    PDK_DOMAIN_POWER,
    PDK_DOMAIN_PLATFORM,
    PDK_DOMAIN_WIFI,
    PDK_DOMAIN_BLE,
    PDK_DOMAIN_BUTTON,
    PDK_DOMAIN_WAKEUP,
    PDK_DOMAIN_CLOUD,
    PDK_DOMAIN_PLAYER,
    PDK_DOMAIN_RECORD,
    PDK_DOMAIN_ALARM,
    PDK_DOMAIN_RECOGNIZED,
    PDK_DOMAIN_PLAY_CONTROL,
    PDK_DOMAIN_MAX,
};

#define PDK_MSG_ID(domain, evt) (((domain) << 16) | (evt))
#define PDK_MSG_DOMAIN(msg) ((msg) >> 16)
#define PDK_MSG_EVT(msg)    ((msg) & 0xffff)
```

- [ ] **Step 6: 更新按键动作枚举**

```c
typedef enum {
    PDK_MSG_BUTTON_ACTION_PRESS_DOWN = 0,
    PDK_MSG_BUTTON_ACTION_CLICK,
    PDK_MSG_BUTTON_ACTION_DOUBLE_CLICK,
    PDK_MSG_BUTTON_ACTION_TRIPLE_CLICK,
    PDK_MSG_BUTTON_ACTION_QUADRUPLE_CLICK,
    PDK_MSG_BUTTON_ACTION_QUINTUPLE_CLICK,
    PDK_MSG_BUTTON_ACTION_SEXTUPLE_CLICK,
    PDK_MSG_BUTTON_ACTION_SEPTUPLE_CLICK,
    PDK_MSG_BUTTON_ACTION_REPEAT_CLICK,
    PDK_MSG_BUTTON_ACTION_SHORT_START,
    PDK_MSG_BUTTON_ACTION_SHORT_UP,
    PDK_MSG_BUTTON_ACTION_LONG_START,
    PDK_MSG_BUTTON_ACTION_LONG_UP,
    PDK_MSG_BUTTON_ACTION_LONG_HOLD,
    PDK_MSG_BUTTON_ACTION_LONG_HOLD_UP,
    PDK_MSG_BUTTON_ACTION_UNKNOWN,
} pdk_msg_button_action_t;

typedef struct {
    uint8_t button_id;
    pdk_msg_button_action_t action;
} pdk_msg_button_evt_t;
```

- [ ] **Step 7: 更新音频项结构体**

```c
struct pdk_msg_audio_item {
    uint8_t playable;
    char id[32];
    char name[64];
} __attribute__((packed));

struct pdk_msg_audio_items {
    uint32_t cnt;
    struct pdk_msg_audio_item items[0];
} __attribute__((packed));
```

- [ ] **Step 8: 更新 invoke 相关类型**

```c
struct pdk_invoke_rsp {
    int err;
    uint8_t data[0];
};

typedef void (*pdk_invoke_worker_t)(void *, uint32_t);
typedef void (*pdk_invoke_sync_worker_t)(void *, uint32_t, struct pdk_invoke_rsp *);
```

- [ ] **Step 9: 更新所有消息事件 ID（第1部分：SYSTEM, INVOKE, POWER, PLATFORM）**

```c
enum {
    /* System事件 */
    PDK_MSG_SYSTEM_START = PDK_MSG_ID(PDK_DOMAIN_SYSTEM, 0),
    PDK_MSG_SYSTEM_NETWORK_PROBE_SUCCESS,
    PDK_MSG_SYSTEM_NETWORK_PROBE_FAIL,
    PDK_MSG_SYSTEM_NETWORK_IP_READY,
    PDK_MSG_SYSTEM_WORK_MODE_CHANGED,
    PDK_MSG_SYSTEM_MAX,

    /* WORKQ */
    PDK_MSG_INVOKE_START = PDK_MSG_ID(PDK_DOMAIN_INVOKE, 0),
    PDK_MSG_INVOKE_SUBMIT,
    PDK_MSG_INVOKE_SYNC_SUBMIT,

    /* Power事件 */
    PDK_MSG_POWER_START = PDK_MSG_ID(PDK_DOMAIN_POWER, 0),
    PDK_MSG_POWER_MAX,

    /* Platform事件 */
    PDK_MSG_PLATFORM_START = PDK_MSG_ID(PDK_DOMAIN_PLATFORM, 0),
    PDK_MSG_PLATFORM_READY = PDK_MSG_PLATFORM_START,
    PDK_MSG_PLATFORM_MAX,
```

- [ ] **Step 10: 更新所有消息事件 ID（第2部分：WIFI, BLE, BUTTON）**

```c
    /* WIFI事件 */
    PDK_MSG_WIFI_START = PDK_MSG_ID(PDK_DOMAIN_WIFI, 0),
    PDK_MSG_WIFI_CONNECTED = PDK_MSG_WIFI_START,
    PDK_MSG_WIFI_DISCONNECTED,
    PDK_MSG_WIFI_SCAN_DONE,
    PDK_MSG_WIFI_IP_GOT,
    PDK_MSG_WIFI_MAX,

    /* BLE事件 */
    PDK_MSG_BLE_START = PDK_MSG_ID(PDK_DOMAIN_BLE, 0),
    PDK_MSG_BLE_CONNECT_DONE = PDK_MSG_BLE_START,
    PDK_MSG_BLE_DISCONNECT_DONE,
    PDK_MSG_BLE_SCAN_DONE,
    PDK_MSG_BLE_MAX,

    /* BT Classic事件 */
    PDK_MSG_BT_SCAN_RESULT = PDK_MSG_ID(PDK_DOMAIN_BLE, 10),
    PDK_MSG_BT_SCAN_DONE,
    PDK_MSG_BT_STATE_CHANGED,
    PDK_MSG_BT_EVENT,
    PDK_MSG_BT_PLAY_STATE_CHANGED,
    PDK_MSG_BT_MAX,

    PDK_MSG_BUTTON_START = PDK_MSG_ID(PDK_DOMAIN_BUTTON, 0),
    PDK_MSG_BUTTON_CHANGE = PDK_MSG_BUTTON_START,
    PDK_MSG_BUTTON_MAX,
```

- [ ] **Step 11: 更新所有消息事件 ID（第3部分：WAKEUP, CLOUD）**

```c
    /* WAKEUP事件 */
    PDK_MSG_WAKEUP_START = PDK_MSG_ID(PDK_DOMAIN_WAKEUP, 0),
    PDK_MSG_WAKEUP_KEYWORD = PDK_MSG_WAKEUP_START,
    PDK_MSG_WAKEUP_COMMAND,
    PDK_MSG_WAKEUP_RECOGNIZED_START,
    PDK_MSG_WAKEUP_RECOGNIZED_FINISH,
    PDK_MSG_WAKEUP_BUTTON,
    PDK_MSG_WAKEUP_BUTTON_START,
    PDK_MSG_WAKEUP_BUTTON_STOP,
    PDK_MSG_WAKEUP_AT_DIALOG_START,
    PDK_MSG_WAKEUP_AT_DIALOG_STOP,
    PDK_MSG_WAKEUP_MAX,

    /* LSChat事件 */
    PDK_MSG_CLOUD_START = PDK_MSG_ID(PDK_DOMAIN_CLOUD, 0),
    PDK_MSG_CLOUD_CONNECTING = PDK_MSG_CLOUD_START,
    PDK_MSG_CLOUD_CONNECTED,
    PDK_MSG_CLOUD_DISCONNECTED,
    PDK_MSG_CLOUD_RECONNECTING,
    PDK_MSG_CLOUD_ERROR,
    PDK_MSG_CLOUD_CLOUD_AUTH_FAILED,
    PDK_MSG_CLOUD_CLOUD_AUTH_SUCCESS,
    PDK_MSG_CLOUD_SESSION_STARTING,
    PDK_MSG_CLOUD_SESSION_STARTED,
    PDK_MSG_CLOUD_SESSION_FINISHED,
    PDK_MSG_CLOUD_TTS_URL,
    PDK_MSG_CLOUD_IAT_START,
    PDK_MSG_CLOUD_IAT_UPDATE,
    PDK_MSG_CLOUD_IAT_END,
    PDK_MSG_CLOUD_TTS_TEXT_START,
    PDK_MSG_CLOUD_TTS_TEXT_UPDATE,
    PDK_MSG_CLOUD_TTS_TEXT_END,
    PDK_MSG_CLOUD_MCP,
    PDK_MSG_CLOUD_MCP_CALL_RESP,
    PDK_MSG_CLOUD_AUDIO_URL,
    PDK_MSG_CLOUD_AUDIO_ITEM,
    PDK_MSG_CLOUD_RECOGNIZED_COMMAND,
    PDK_MSG_CLOUD_RECOGNIZED_COMMAND_WITH_TIMER,
    PDK_MSG_CLOUD_VAD,
    PDK_MSG_CLOUD_EMOJI,
    PDK_MSG_CLOUD_MCP_EMOJI,
    PDK_MSG_CLOUD_MCP_CHAT_EXIT,
    PDK_MSG_CLOUD_MCP_IMAGE_RECOGNITION,
    PDK_MSG_CLOUD_ROLE_SETTING_QRCODE,
    PDK_MSG_CLOUD_VPR_INFO,
    PDK_MSG_CLOUD_VPR_FEATURE,
    PDK_MSG_CLOUD_STANDBY_TEXTS,
    PDK_MSG_CLOUD_SHOW_QRCODE,
    PDK_MSG_CLOUD_OPEN_INFO,
    PDK_MSG_CLOUD_MAX,
```

- [ ] **Step 12: 更新所有消息事件 ID（第4部分：PLAYER, RECORD, ALARM, RECOGNIZED, PLAY_CONTROL）**

```c
    /* Player事件 */
    PDK_MSG_PLAYER_START = PDK_MSG_ID(PDK_DOMAIN_PLAYER, 0),
    PDK_MSG_PLAYER_TTS_PLAYING,
    PDK_MSG_PLAYER_TTS_PAUSED,
    PDK_MSG_PLAYER_TTS_STOPED,
    PDK_MSG_PLAYER_MAX,

    /* Record事件 */
    PDK_MSG_RECORD_START = PDK_MSG_ID(PDK_DOMAIN_RECORD, 0),
    PDK_MSG_RECORD_MAX,

    /* Alarm事件 */
    PDK_MSG_ALARM_START = PDK_MSG_ID(PDK_DOMAIN_ALARM, 0),
    PDK_MSG_ALARM_TRIGGER,
    PDK_MSG_ALARM_CREATE,
    PDK_MSG_ALARM_DELETE,
    PDK_MSG_ALARM_QUERY,
    PDK_MSG_ALARM_MAX,

    /* 命令词处理事件 */
    PDK_MSG_RECOGNIZED_START = PDK_MSG_ID(PDK_DOMAIN_RECOGNIZED, 0),
    PDK_MSG_RECOGNIZED_ONLINE_COMMAND = PDK_MSG_RECOGNIZED_START,
    PDK_MSG_RECOGNIZED_OFFLINE_COMMAND,
    PDK_MSG_RECOGNIZED_SESSION_FINISH,
    PDK_MSG_RECOGNIZED_MAX,

    /* PlayControl事件 */
    PDK_MSG_PLAY_CONTROL_START = PDK_MSG_ID(PDK_DOMAIN_PLAY_CONTROL, 0),
    PDK_MSG_PLAY_CONTROL_PLAY,
    PDK_MSG_PLAY_CONTROL_PAUSE,
    PDK_MSG_PLAY_CONTROL_NEXT,
    PDK_MSG_PLAY_CONTROL_PREVIOUS,
    PDK_MSG_PLAY_CONTROL_REPLAY,
    PDK_MSG_PLAY_CONTROL_MAX,
};
```

- [ ] **Step 13: 更新 wakeup 结构体和回调类型**

```c
struct pdk_msg_wakeup {
    char keyword[64];
};

typedef void (*pdk_msg_cb_t)(void *unused, uint32_t msg_id, void *data, uint32_t len, void *user_data);
```

- [ ] **Step 14: 更新函数声明**

```c
int pdk_msg_init(void);
int pdk_msg_pub(uint32_t msg_id, void *data, uint32_t len);
int pdk_msg_sub(uint32_t msg_id, pdk_msg_cb_t cb, void *user_data);
int pdk_msg_unsub(uint32_t msg_id, pdk_msg_cb_t cb);

int pdk_invoke(pdk_invoke_worker_t worker, void *data, uint32_t len);
int pdk_invoke_sync(pdk_invoke_sync_worker_t worker, void *data, uint32_t len,
                    struct pdk_invoke_rsp *rsp, uint32_t timeout);

#ifdef __cplusplus
}
#endif

#endif
```

- [ ] **Step 15: 验证头文件编译**

```bash
cd /media/oem/Data1/project/arcs/voiceassistant
gcc -c -I src/framework src/framework/pdk_msg.h -o /tmp/test_pdk_msg.o 2>&1 | head -20
```

Expected: 编译通过或仅有 include 路径相关的警告

- [ ] **Step 16: Commit 头文件重命名**

```bash
git add src/framework/pdk_msg.h src/framework/pdk_msg_structure.h
git commit -m "refactor(framework): rename voice_msg to pdk_msg - headers only

重命名消息框架头文件和所有类型定义：
- pdk_msg.h → pdk_msg.h
- voice_msg_structure.h → pdk_msg_structure.h
- PDK_MSG_* → PDK_MSG_*
- PDK_DOMAIN_* → PDK_DOMAIN_*
- voice_msg_*_t → pdk_msg_*_t

这是彻底重构的第一步，仅更新头文件定义。

Co-Authored-By: Claude Opus 4.6 <noreply@anthropic.com>"
```

---

### Task 2: 重命名消息框架实现文件

**Files:**
- Rename: `src/framework/pdk_msg.c` → `src/framework/pdk_msg.c`
- Modify: `src/framework/pdk_msg.c` (更新所有函数实现)
- Modify: `src/framework/CMakeLists.txt`

- [ ] **Step 1: 重命名实现文件**

```bash
cd src/framework
git mv pdk_msg.c pdk_msg.c
```

- [ ] **Step 2: 更新 pdk_msg.c 中的 include**

```c
#include <assert.h>
#include <stdint.h>
#include <string.h>
#include <stddef.h>
#include <stdio.h>

#include "FreeRTOS.h"
#include "task.h"
#include "semphr.h"

#include "sys_init.h"
#include "lisa_log.h"
#include "ebus/ebus.h"
#include "pdk_msg.h"
#include "sysheap.h"

#define TAG "pdk.msg"
```

- [ ] **Step 3: 更新全局变量命名**

```c
static ebus_chn_t *pdk_default_chn = NULL;

struct pdk_invoke {
    pdk_invoke_worker_t worker;
    uint32_t data_len;
    uint8_t data[0];
};

struct pdk_invoke_sync {
    pdk_invoke_sync_worker_t worker;
    struct pdk_invoke_rsp *rsp;
    uint32_t data_len;
    uint8_t data[0];
};

static SemaphoreHandle_t pdk_invoke_sync_resp_sem = NULL;
static SemaphoreHandle_t pdk_invoke_sync_lock = NULL;
```

- [ ] **Step 4: 更新 invoke submit 回调函数**

```c
static void pdk_invoke_sumbit_msg_received(void *unused, uint32_t evt, void *data,
                                           uint32_t len, void *user_data)
{
    struct pdk_invoke *invoke = (struct pdk_invoke *)data;
    if (invoke == NULL) {
        return;
    }

    LOGI("pdk invoke, worker: %p, data: %p, len: %d", invoke->worker, invoke->data, invoke->data_len);

    if (invoke->worker) {
        invoke->worker(invoke->data, invoke->data_len);
    }
}

static void pdk_invoke_sync_sumbit_msg_received(void *unused, uint32_t evt, void *data,
                                                 uint32_t len, void *user_data)
{
    struct pdk_invoke_sync *invoke = (struct pdk_invoke_sync *)data;
    if (invoke == NULL) {
        return;
    }

    LOGI("pdk invoke, worker: %p, data: %p, len: %d", invoke->worker, invoke->data, invoke->data_len);

    if (invoke->worker) {
        invoke->worker(invoke->data, invoke->data_len, invoke->rsp);
    }

    xSemaphoreGive(pdk_invoke_sync_resp_sem);
}
```

- [ ] **Step 5: 更新 pdk_invoke 函数**

```c
int pdk_invoke(pdk_invoke_worker_t worker, void *data, uint32_t len)
{
    if (worker == NULL) {
        return -1;
    }

    struct pdk_invoke *invoke = psram_malloc(sizeof(*invoke) + len);
    if (invoke == NULL) {
        return -1;
    }

    invoke->worker = worker;
    invoke->data_len = len;

    if (len) {
        memcpy(invoke->data, data, len);
    }

    if (pdk_msg_pub(PDK_MSG_INVOKE_SUBMIT, invoke, sizeof(*invoke) + len) != 0) {
        psram_free(invoke);
        return -1;
    }

    return 0;
}
```

- [ ] **Step 6: 更新 pdk_invoke_sync 函数**

```c
int pdk_invoke_sync(pdk_invoke_sync_worker_t worker, void *data, uint32_t len,
                    struct pdk_invoke_rsp *rsp, uint32_t timeout)
{
    if (worker == NULL || rsp == NULL) {
        return -1;
    }

    struct pdk_invoke_sync *invoke_sync = psram_malloc(sizeof(*invoke_sync) + len);
    if (invoke_sync == NULL) {
        return -1;
    }

    invoke_sync->worker = worker;
    invoke_sync->data_len = len;
    invoke_sync->rsp = rsp;

    if (len) {
        memcpy(invoke_sync->data, data, len);
    }

    BaseType_t r = xSemaphoreTake(pdk_invoke_sync_lock, timeout);
    if (r != pdPASS) {
        psram_free(invoke_sync);
        return -1;
    }

    xSemaphoreTake(pdk_invoke_sync_resp_sem, 0);
    pdk_msg_pub(PDK_MSG_INVOKE_SYNC_SUBMIT, invoke_sync, sizeof(*invoke_sync) + len);
    r = xSemaphoreTake(pdk_invoke_sync_resp_sem, timeout);

    xSemaphoreGive(pdk_invoke_sync_lock);

    return r == pdPASS ? 0 : -1;
}
```

- [ ] **Step 7: 更新 pdk_msg_init 函数**

```c
int pdk_msg_init(void)
{
    int r;
    ebus_handle_t *bus;
    ebus_chn_t *chn;

    r = ebus_init();
    LOGI("pdk_msg_init, ebus_init ret:%d", r);
    assert(r == 0);

    bus = ebus_create_async("pdk.ebus", 128, 32 * 1024, 6);
    LOGI("pdk_msg_init, ebus_create ret:%p", bus);
    assert(bus);

    pdk_default_chn = ebus_chn_create_attach(bus, "pdk.ebus.default");
    LOGI("pdk_msg_init, ebus_chn_create_attach ret:%p", pdk_default_chn);
    assert(pdk_default_chn);

    pdk_invoke_sync_lock = xSemaphoreCreateMutex();
    assert(pdk_invoke_sync_lock);

    pdk_invoke_sync_resp_sem = xSemaphoreCreateBinary();
    assert(pdk_invoke_sync_resp_sem);

    pdk_msg_sub(PDK_MSG_INVOKE_SUBMIT, pdk_invoke_sumbit_msg_received, NULL);
    pdk_msg_sub(PDK_MSG_INVOKE_SYNC_SUBMIT, pdk_invoke_sync_sumbit_msg_received, NULL);

    return 0;
}

SYS_INIT(pdk_msg_init, SYS_INIT_LEVEL_PRE_APPLICATION, 30);
```

- [ ] **Step 8: 更新 pdk_msg_pub 函数**

```c
int pdk_msg_pub(uint32_t evt, void *data, uint32_t len)
{
    ebus_chn_t *chn;
    int r;

    chn = pdk_default_chn;
    if (chn == NULL) {
        LOGE("pdk msg chn is null, evt:%d", evt);
        return -1;
    }

    r = ebus_message_pub_async(chn, evt, data, len);
    if (r != 0) {
        LOGE("pdk msg pub failed, evt:%d", evt);
        return -1;
    }

    return 0;
}
```

- [ ] **Step 9: 更新 pdk_msg_sub 和 pdk_msg_unsub 函数**

```c
int pdk_msg_sub(uint32_t evt, pdk_msg_cb_t cb, void *user_data)
{
    ebus_chn_t *chn;
    int r;

    chn = pdk_default_chn;
    if (chn == NULL) {
        LOGE("pdk msg chn is null, evt:%d", evt);
        return -1;
    }

    r = ebus_message_subscribe(chn, EBUS_SUBSCRIBER_TYPE_ASYNC, evt, (ebus_chn_cb_t)cb, user_data);
    if (r != 0) {
        LOGE("pdk msg sub failed, evt:%d", evt);
        return -1;
    }

    return 0;
}

int pdk_msg_unsub(uint32_t evt, pdk_msg_cb_t cb)
{
    ebus_chn_t *chn;
    int r;

    chn = pdk_default_chn;
    if (chn == NULL) {
        LOGE("pdk msg chn is null, evt:%d", evt);
        return -1;
    }

    r = ebus_message_unsubscribe(chn, (ebus_chn_cb_t)cb);
    if (r != 0) {
        LOGE("pdk msg unsub failed, evt:%d", evt);
        return -1;
    }

    return 0;
}
```

- [ ] **Step 10: 更新 CMakeLists.txt**

```cmake
# src/framework/CMakeLists.txt
zephyr_library()

zephyr_library_sources(
    pdk_msg.c
)

zephyr_library_include_directories(
    ${CMAKE_CURRENT_SOURCE_DIR}
)
```

- [ ] **Step 11: Commit 实现文件重命名**

```bash
git add src/framework/pdk_msg.c src/framework/CMakeLists.txt
git commit -m "refactor(framework): rename voice_msg to pdk_msg - implementation

更新消息框架实现文件：
- pdk_msg.c → pdk_msg.c
- 更新所有函数实现和内部变量命名
- 更新 CMakeLists.txt 构建配置

Co-Authored-By: Claude Opus 4.6 <noreply@anthropic.com>"
```

---

由于这是一个非常大的重构计划，完整的计划文档会非常长。让我先保存当前的部分，然后继续添加剩余的任务。

这个计划包含以下主要阶段：

**阶段 1：核心框架重构** (已完成上述 Task 1-2)
- Task 1: 重命名消息框架头文件
- Task 2: 重命名消息框架实现文件

**阶段 2：播放器框架重构** (需要继续添加)
- Task 3: 重命名播放器头文件
- Task 4: 重命名播放器实现文件

**阶段 3：品类通用代码重构** (需要继续添加)
- Task 5-8: 更新 src/category/comm/ 下的所有消息文件

**阶段 4：品类实现重构** (需要继续添加)
- Task 9-12: 更新 src/category/{evb,yuba,ebike}/ 下的播放器实现

**阶段 5：系统服务重构** (需要继续添加)
- Task 13-20: 更新 src/system/, src/server/, src/middleware/ 下的所有引用

**阶段 6：应用代码重构** (需要继续添加)
- Task 21-30: 更新所有应用代码

**阶段 7：文档更新** (需要继续添加)
- Task 31-35: 更新所有文档

你希望我：
1. 继续完成完整的详细计划（会非常长，可能需要分多个文件）
2. 还是直接开始执行当前已有的部分，边执行边完善计划？