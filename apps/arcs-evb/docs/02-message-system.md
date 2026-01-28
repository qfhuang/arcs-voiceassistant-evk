# 消息系统与消息流转

## 消息系统概述

ARCS-EVB 采用**发布-订阅 (Pub/Sub)** 的事件驱动架构，基于 **ebus 软件总线框架**实现，支持：
- 异步消息处理
- 同步调用机制
- 多订阅者支持

**核心文件**：
- `src/framework/voice_msg.h` - 消息定义
- `src/framework/voice_msg.c` - 消息实现
- `modules/ebus/` - 底层事件总线

## 消息编码方案

消息 ID 为 32 位整数，采用分层设计：

```c
#define VOICE_MSG_ID(domain, evt)  (((domain) << 16) | (evt))
#define VOICE_MSG_DOMAIN(msg)      ((msg) >> 16)
#define VOICE_MSG_EVT(msg)         ((msg) & 0xffff)
```

- **高 16 位**: Domain（消息域，0-14）
- **低 16 位**: Event（事件编号，0-65535）

## 消息域定义

```c
enum {
    VOICE_DOMAIN_APPLICATION = 0,   // 应用自定义
    VOICE_DOMAIN_SYSTEM,            // 系统事件
    VOICE_DOMAIN_INVOKE,            // 异步调用
    VOICE_DOMAIN_POWER,             // 电源事件
    VOICE_DOMAIN_PLATFORM,          // 平台事件
    VOICE_DOMAIN_WIFI,              // WiFi 事件
    VOICE_DOMAIN_BLE,               // 蓝牙事件
    VOICE_DOMAIN_BUTTON,            // 按键事件
    VOICE_DOMAIN_WAKEUP,            // 唤醒事件
    VOICE_DOMAIN_CLOUD,             // 云端事件
    VOICE_DOMAIN_PLAYER,            // 播放器事件
    VOICE_DOMAIN_RECORD,            // 录音事件
    VOICE_DOMAIN_ALARM,             // 闹钟事件
    VOICE_DOMAIN_RECOGNIZED,        // 识别事件
    VOICE_DOMAIN_PLAY_CONTROL,      // 播放控制
};
```

## 核心消息类型

### 系统消息
```c
VOICE_MSG_SYSTEM_NETWORK_PROBE_SUCCESS  // 网络探测成功
VOICE_MSG_SYSTEM_NETWORK_PROBE_FAIL     // 网络探测失败
```

### 平台消息
```c
VOICE_MSG_PLATFORM_READY                // 平台就绪
```

### WiFi 消息
```c
VOICE_MSG_WIFI_CONNECTED                // WiFi 已连接
VOICE_MSG_WIFI_DISCONNECTED             // WiFi 断开
VOICE_MSG_WIFI_IP_GOT                   // 获取到 IP
```

### 按键消息
```c
VOICE_MSG_BUTTON_CHANGE                 // 按键状态变化

// 按键动作类型
typedef enum {
    VOICE_MSG_BUTTON_ACTION_PRESS_DOWN,
    VOICE_MSG_BUTTON_ACTION_CLICK,
    VOICE_MSG_BUTTON_ACTION_DOUBLE_CLICK,
    VOICE_MSG_BUTTON_ACTION_LONG_START,
    VOICE_MSG_BUTTON_ACTION_LONG_UP,
    VOICE_MSG_BUTTON_ACTION_LONG_HOLD,
    // ...
} voice_msg_button_action_t;
```

### 唤醒消息
```c
VOICE_MSG_WAKEUP_KEYWORD                // 唤醒词识别
VOICE_MSG_WAKEUP_COMMAND                // 命令识别
VOICE_MSG_WAKEUP_BUTTON_START           // 按键唤醒开始
VOICE_MSG_WAKEUP_BUTTON_STOP            // 按键唤醒停止
```

### 云端消息
```c
VOICE_MSG_CLOUD_CONNECTING              // 连接中
VOICE_MSG_CLOUD_CONNECTED               // 已连接
VOICE_MSG_CLOUD_DISCONNECTED            // 断开连接
VOICE_MSG_CLOUD_SESSION_STARTED         // 会话开始
VOICE_MSG_CLOUD_SESSION_FINISHED        // 会话结束
VOICE_MSG_CLOUD_TTS_URL                 // TTS 音频 URL
VOICE_MSG_CLOUD_TTS_TEXT_START          // TTS 文本开始
VOICE_MSG_CLOUD_TTS_TEXT_UPDATE         // TTS 文本更新
VOICE_MSG_CLOUD_TTS_TEXT_END            // TTS 文本结束
VOICE_MSG_CLOUD_IAT_START               // 语音识别开始
VOICE_MSG_CLOUD_IAT_UPDATE              // 语音识别更新
VOICE_MSG_CLOUD_IAT_END                 // 语音识别结束
```

## 消息 API

```c
// 初始化消息系统
int voice_msg_init(void);

// 发布消息
int voice_msg_pub(uint32_t msg_id, void *data, uint32_t len);

// 订阅消息
int voice_msg_sub(uint32_t msg_id, voice_msg_cb_t cb, void *user_data);

// 取消订阅
int voice_msg_unsub(uint32_t msg_id, voice_msg_cb_t cb);

// 回调函数类型
typedef void (*voice_msg_cb_t)(void *unused, uint32_t msg_id,
                               void *data, uint32_t len, void *user_data);
```

## 消息流转示例

### 语音唤醒流程
```
用户说唤醒词
    │
    ▼
AP 核算法检测到唤醒词
    │
    ▼ IPC
CP 核发布 VOICE_MSG_WAKEUP_KEYWORD
    │
    ├─► voice_wakeup_keyword() 处理
    │       └── start_voice_cloud() 启动云端会话
    │
    └─► voice_player_play_msg() 处理
            └── 播放唤醒提示音
```

### WiFi 连接到云端流程
```
WiFi 驱动报告连接成功
    │
    ▼
VOICE_MSG_WIFI_IP_GOT
    │
    ▼
voice_wifi_ip_got()
    ├── app_datas->wifi_connected = 1
    └── network_probe_start()
            │
            ▼
        VOICE_MSG_SYSTEM_NETWORK_PROBE_SUCCESS
            │
            ▼
        voice_system_network_probe_success()
            ├── app_datas->network_connected = 1
            └── voice_cloud_connect()
                    │
                    ▼
                VOICE_MSG_CLOUD_CONNECTED
                    │
                    ▼
                voice_cloud_connected()
                    ├── app_datas->voice_cloud_connected = 1
                    └── lsc_music_active()
```

### 按键唤醒流程
```
用户按下按键
    │
    ▼
VOICE_MSG_BUTTON_CHANGE (action=PRESS_DOWN)
    │
    ▼
voice_wakeup_button_event()
    │
    ▼
VOICE_MSG_WAKEUP_BUTTON_START
    │
    ▼
voice_msg_btn_wakeup_start()
    └── voice_cloud_audio_recognition_start()
            │
        用户松开按键
            │
            ▼
        VOICE_MSG_BUTTON_CHANGE (action=SHORT_UP)
            │
            ▼
        voice_wakeup_button_event()
            │
            ▼
        VOICE_MSG_WAKEUP_BUTTON_STOP
            │
            ▼
        voice_msg_btn_wakeup_stop()
            └── voice_cloud_audio_recognition_stop()
```

## ebus 底层实现

ebus 是一个异步事件总线框架：

```c
// 创建异步总线
bus = ebus_create_async("voice.ebus",
                        128,        // 队列大小
                        32*1024,    // 线程栈大小
                        6);         // 线程优先级

// 创建通道
chn = ebus_chn_create_attach(bus, "voice.ebus.default");
```

**消息处理线程工作流程**：
```
循环:
  1. 从队列获取消息
  2. 获取通道互斥锁
  3. 遍历所有订阅者
  4. 调用匹配的订阅者回调
  5. 释放互斥锁
  6. 释放消息数据
```

## 消息域速查表

| 域 | 值 | 用途 |
|---|---|------|
| VOICE_DOMAIN_APPLICATION | 0 | 应用自定义 |
| VOICE_DOMAIN_SYSTEM | 1 | 系统事件 |
| VOICE_DOMAIN_INVOKE | 2 | 异步调用 |
| VOICE_DOMAIN_POWER | 3 | 电源事件 |
| VOICE_DOMAIN_PLATFORM | 4 | 平台事件 |
| VOICE_DOMAIN_WIFI | 5 | WiFi 事件 |
| VOICE_DOMAIN_BLE | 6 | 蓝牙事件 |
| VOICE_DOMAIN_BUTTON | 7 | 按键事件 |
| VOICE_DOMAIN_WAKEUP | 8 | 唤醒事件 |
| VOICE_DOMAIN_CLOUD | 9 | 云端事件 |
| VOICE_DOMAIN_PLAYER | 10 | 播放器事件 |
| VOICE_DOMAIN_RECORD | 11 | 录音事件 |
| VOICE_DOMAIN_ALARM | 12 | 闹钟事件 |
| VOICE_DOMAIN_RECOGNIZED | 13 | 识别事件 |
| VOICE_DOMAIN_PLAY_CONTROL | 14 | 播放控制 |
