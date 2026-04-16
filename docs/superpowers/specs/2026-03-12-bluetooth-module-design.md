# 蓝牙模块 (3.3) 设计文档

## 概述

为 sunra-e-bike 应用实现蓝牙 AT 命令模块，角色为 BT Source（AI Module 向蓝牙耳机发送音频）。基于 arcs-sdk 的 `lisa_bluetooth` 和 `bt_audio_framework` 组件。

## 需求摘要

实现 8 个 AT 命令 + 3 个 URC：

| 命令 | 类型 | 说明 |
|------|------|------|
| AT+BTSCAN=\<timeout\> | write | 扫描蓝牙设备（1-30秒，0=停止） |
| AT+BTCONN=\<addr\> | write | 通过 MAC 地址连接设备 |
| AT+BTDISCONN | run | 断开当前连接 |
| AT+BTINFO? | read | 查询已连接设备信息 |
| AT+BTDEL=\<addr\>/ALL | write | 删除配对记录 |
| AT+BTAUTO?/=\<en\> | read/write | 自动回连开关 |
| AT+BTMIC? | read | 查询 MIC 能力 |
| AT+BTPLAY?/=\<state\> | read/write | 手机音频状态同步 + A2DP 通道管理 |
| +BTSCAN (URC) | 上报 | 扫描结果逐条上报 + DONE |
| +BTSTATE (URC) | 上报 | 连接状态变化 |
| +BTEVENT (URC) | 上报 | 耳机按键事件（播放/暂停/切歌/音量） |

## 架构

```
AT UART (at_cmd_bt.c)          bt_manager (bt_manager.c/h)         SDK
┌─────────────────┐           ┌──────────────────────┐        ┌──────────┐
│ AT+BTSCAN=5     │──write──→│ bt_manager_scan_start │──────→│ inquiry  │
│ AT+BTCONN=addr  │──write──→│ bt_manager_connect    │──────→│ connect  │
│ AT+BTDISCONN    │──run───→ │ bt_manager_disconnect │──────→│ disconnect│
│ AT+BTINFO?      │──read──→ │ get_connected_info    │       │          │
│ AT+BTDEL=addr   │──write──→│ delete_paired         │──────→│ unpair   │
│ AT+BTAUTO=1     │──write──→│ set_auto_connect      │──────→│ KV store │
│ AT+BTMIC?       │──read──→ │ get_mic_support       │       │          │
│ AT+BTPLAY=1     │──write──→│ set_play_state        │──────→│ vintf    │
│                 │          │                        │       │          │
│ +BTSCAN URC   ←│──callback│ scan_result_cb         │←──────│ discovery│
│ +BTSTATE URC  ←│──callback│ state_change_cb        │←──────│ conn evt │
│ +BTEVENT URC  ←│──callback│ bt_event_cb            │←──────│ AVRCP    │
└─────────────────┘           └──────────────────────┘        └──────────┘
```

## 文件结构

```
apps/sunra-e-bike/
├── at_service/at_cmd_bt.c     — AT 命令处理层（参数解析、响应格式化、URC发送）
├── src/bt_manager.c           — 蓝牙业务逻辑（扫描、连接、A2DP流、AVRCP事件）
├── src/bt_manager.h           — bt_manager 公共接口
└── tools/at_test.py           — 更新 BT 测试用例
```

## bt_manager.h 接口

```c
#ifndef __BT_MANAGER_H__
#define __BT_MANAGER_H__

#include <stdbool.h>
#include <stdint.h>

/* 蓝牙连接状态 */
enum bt_conn_state {
    BT_STATE_DISCONNECTED = 0,
    BT_STATE_CONNECTING = 1,
    BT_STATE_CONNECTED = 2,
    BT_STATE_CONNECT_FAILED = 3,
};

/* 断连原因 */
enum bt_disconn_reason {
    BT_REASON_LOCAL = 0,
    BT_REASON_REMOTE = 1,
    BT_REASON_TIMEOUT = 2,
    BT_REASON_LINK_LOSS = 3,
};

/* 播放状态 */
enum bt_play_state {
    BT_PLAY_STOP = 0,
    BT_PLAY_PLAYING = 1,
    BT_PLAY_PAUSED = 2,
};

/* 耳机事件 */
enum bt_headset_event {
    BT_EVT_PLAY_PAUSE = 0,
    BT_EVT_NEXT = 1,
    BT_EVT_PREV = 2,
    BT_EVT_VOL_UP = 3,
    BT_EVT_VOL_DOWN = 4,
    BT_EVT_CALL_ACCEPT = 5,
    BT_EVT_CALL_REJECT = 6,
};

/* 已连接设备信息 */
typedef struct {
    char name[64];
    char addr[18]; /* "XX:XX:XX:XX:XX:XX" */
    int type;      /* 0=未知, 1=耳机, 2=音箱, 3=其他音频 */
    int battery;   /* 0-100, -1=不支持 */
} bt_device_info_t;

/* 扫描结果 */
typedef struct {
    int index;
    char name[64];
    char addr[18];
    int rssi;
    int type;
} bt_scan_result_t;

/* 回调类型 */
typedef void (*bt_scan_result_cb_t)(const bt_scan_result_t *result);
typedef void (*bt_scan_done_cb_t)(int count);
typedef void (*bt_state_change_cb_t)(int state, const char *addr, const char *name, int reason);
typedef void (*bt_event_cb_t)(int event);

/* 回调结构体 */
typedef struct {
    bt_scan_result_cb_t on_scan_result;
    bt_scan_done_cb_t on_scan_done;
    bt_state_change_cb_t on_state_change;
    bt_event_cb_t on_event;
} bt_manager_callbacks_t;

/* 初始化 */
int bt_manager_init(const bt_manager_callbacks_t *cbs);

/* 扫描 */
int bt_manager_scan_start(int timeout_sec);
int bt_manager_scan_stop(void);

/* 连接/断开 */
int bt_manager_connect(const char *mac_addr);
int bt_manager_disconnect(void);

/* 查询 */
int bt_manager_get_connected_info(bt_device_info_t *info);
bool bt_manager_is_connected(void);

/* 配对管理 */
int bt_manager_delete_paired(const char *mac_addr);
int bt_manager_delete_all_paired(void);

/* 自动回连 */
int bt_manager_set_auto_connect(bool enable);
bool bt_manager_get_auto_connect(void);

/* MIC 能力 */
bool bt_manager_get_mic_support(void);

/* 播放状态同步 + A2DP 通道 */
int bt_manager_set_play_state(int state);
int bt_manager_get_play_state(void);

#endif /* __BT_MANAGER_H__ */
```

## 初始化流程

```
SYS_INIT(at_cmd_bt_init, SYS_INIT_LEVEL_PRE_APPLICATION, 56)
  → pdk_msg_sub(PDK_MSG_PLATFORM_READY, on_platform_ready)
    → bt_manager_init(&callbacks)
      → bt_vintf_init()
      → lisa_bluetooth_register_discovery_callback()
      → 从 KV 读取 "bt_auto_connect" 配置
      → 如果 auto_connect=1 且有上次配对地址，发起回连
```

## AT+BTPLAY 与 A2DP 通道管理

```
AT+BTPLAY=1 (手机开始播放)
  → bt_manager_set_play_state(BT_PLAY_PLAYING)
    → 记录 play_state = 1
    → 如果已连接蓝牙耳机 && A2DP 通道未打开
      → vintf_profile_open(VINTF_PROFILE_PLAYBACK, ...)
      → open_complete_callback → A2DP 就绪
      → I2S 数据可转发到蓝牙耳机

AT+BTPLAY=0 (手机停止)
  → bt_manager_set_play_state(BT_PLAY_STOP)
    → 记录 play_state = 0
    → 如果 A2DP 通道已打开
      → vintf_profile_close()

AT+BTPLAY=2 (手机暂停)
  → bt_manager_set_play_state(BT_PLAY_PAUSED)
    → 记录 play_state = 2
    → 暂停发送音频数据（保持 A2DP 通道打开）
```

## ebus 消息扩展

在 pdk_msg.h 的 BLE 域新增 BT Classic 事件（复用 PDK_DOMAIN_BLE，从 event=10 开始避免冲突）：

```c
/* BT Classic 事件（复用 BLE 域） */
PDK_MSG_BT_SCAN_RESULT = PDK_MSG_ID(PDK_DOMAIN_BLE, 10),
PDK_MSG_BT_SCAN_DONE,
PDK_MSG_BT_STATE_CHANGED,
PDK_MSG_BT_EVENT,
PDK_MSG_BT_PLAY_STATE_CHANGED,
```

## 设备类型判断

当前简化处理：所有扫描到的音频设备固定报 type=1（耳机）。后续可基于 CoD 字段细化。

## KV 存储键

| Key | 类型 | 说明 |
|-----|------|------|
| `bt_auto_connect` | int | 0=禁用, 1=启用自动回连 |
| `bt_last_addr` | string | 上次配对成功的 MAC 地址 |
| `bt_last_name` | string | 上次配对成功的设备名 |

## 测试计划

更新 at_test.py，BT 从 "Stub" 提升为完整测试模块：

1. **AT+BTAUTO 读写** — 查询默认值、设置、再查询验证
2. **AT+BTMIC 查询** — 验证返回格式 `+BTMIC:<0|1>`
3. **AT+BTPLAY 状态** — 设置各状态、查询验证
4. **AT+BTSCAN 扫描** — 发起扫描、等待 URC 或超时、停止扫描
5. **AT+BTINFO 查询** — 未连接时验证返回 `+BTINFO:NONE`
6. **AT+BTDEL 删除** — `AT+BTDEL=ALL` 清空配对
7. **AT+BTCONN/BTDISCONN** — 需要实际设备，标记为可选

## 决策记录

- 设备类型：固定为耳机(type=1)，后续基于 CoD 细化
- BTPLAY：状态记录 + A2DP 通道管理
- ebus：复用 PDK_DOMAIN_BLE 域
- 初始化：通过 SYS_INIT + PLATFORM_READY 消息触发
