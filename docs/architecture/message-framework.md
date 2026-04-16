# PDK 消息框架说明

## 概述

PDK 消息框架是整个系统的核心通信机制，基于 ebus 模块实现了应用层的发布/订阅消息系统。

> **历史命名说明**：框架 API 使用 `voice_msg_*` 前缀是历史原因（项目最初为语音助手方案）。实际上这是一个**通用的消息框架**，适用于所有类型的应用（语音、扫描笔、电动车等）。

## 核心 API

### 初始化

```c
int pdk_msg_init(void);
```

系统启动时自动调用，初始化消息总线。

### 订阅消息

```c
int pdk_msg_sub(uint32_t msg_id, pdk_msg_cb_t cb, void *user_data);
```

订阅指定的消息 ID，当消息发布时会调用回调函数。

**参数：**
- `msg_id` - 消息 ID（由 domain 和 event 组成）
- `cb` - 回调函数
- `user_data` - 用户数据，会传递给回调函数

**示例：**
```c
static void on_wifi_connected(void *unused, uint32_t msg_id,
                               void *data, uint32_t len, void *user_data) {
    LOGI("WiFi connected");
    // 处理 WiFi 连接事件
}

// 订阅 WiFi 连接事件
pdk_msg_sub(PDK_MSG_WIFI_CONNECTED, on_wifi_connected, NULL);
```

### 发布消息

```c
int pdk_msg_pub(uint32_t msg_id, void *data, uint32_t len);
```

发布消息到消息总线，所有订阅者会收到通知。

**参数：**
- `msg_id` - 消息 ID
- `data` - 消息数据指针
- `len` - 数据长度

**示例：**
```c
// 发布 WiFi 连接事件
pdk_msg_pub(PDK_MSG_WIFI_CONNECTED, NULL, 0);

// 发布带数据的消息
struct button_event evt = {.button_id = 1, .action = CLICK};
pdk_msg_pub(PDK_MSG_BUTTON_CHANGE, &evt, sizeof(evt));
```

### 取消订阅

```c
int pdk_msg_unsub(uint32_t msg_id, pdk_msg_cb_t cb);
```

取消订阅指定的消息。

## 消息 ID 结构

消息 ID 由两部分组成：
- **Domain（域）**：高 16 位，表示消息所属的功能域
- **Event（事件）**：低 16 位，表示具体的事件类型

```c
#define PDK_MSG_ID(domain, evt) (((domain) << 16) | (evt))
#define PDK_MSG_DOMAIN(msg) ((msg) >> 16)
#define PDK_MSG_EVT(msg)    ((msg) & 0xffff)
```

## 消息域（Domains）

| 域 | 说明 | 适用场景 |
|----|------|----------|
| SYSTEM | 系统事件 | 所有应用 |
| INVOKE | 工作队列调用 | 所有应用 |
| POWER | 电源管理 | 所有应用 |
| PLATFORM | 平台就绪 | 所有应用 |
| WIFI | WiFi 事件 | 需要 WiFi 的应用 |
| BLE | 蓝牙事件 | 需要蓝牙的应用 |
| BUTTON | 按键事件 | 有按键输入的应用 |
| WAKEUP | 唤醒事件 | 语音应用 |
| CLOUD | 云端服务 | 语音应用 |
| PLAYER | 播放器事件 | 音频应用 |
| RECORD | 录音事件 | 音频应用 |
| ALARM | 闹钟事件 | 语音应用 |
| RECOGNIZED | 识别结果 | 语音应用 |
| PLAY_CONTROL | 播放控制 | 音频应用 |

## 常用消息事件

### 系统事件

```c
PDK_MSG_SYSTEM_START                  // 系统启动
PDK_MSG_SYSTEM_NETWORK_PROBE_SUCCESS  // 网络探测成功
PDK_MSG_SYSTEM_NETWORK_PROBE_FAIL     // 网络探测失败
PDK_MSG_SYSTEM_NETWORK_IP_READY       // 网络 IP 就绪
PDK_MSG_SYSTEM_WORK_MODE_CHANGED      // 工作模式改变
```

### WiFi 事件

```c
PDK_MSG_WIFI_CONNECTED      // WiFi 连接成功
PDK_MSG_WIFI_DISCONNECTED   // WiFi 断开
PDK_MSG_WIFI_SCAN_DONE      // WiFi 扫描完成
PDK_MSG_WIFI_IP_GOT         // 获取到 IP 地址
```

### 蓝牙事件

```c
PDK_MSG_BLE_CONNECT_DONE    // BLE 连接完成
PDK_MSG_BLE_DISCONNECT_DONE // BLE 断开
PDK_MSG_BLE_SCAN_DONE       // BLE 扫描完成

PDK_MSG_BT_SCAN_RESULT      // BT Classic 扫描结果
PDK_MSG_BT_STATE_CHANGED    // BT 状态改变
PDK_MSG_BT_PLAY_STATE_CHANGED // BT 播放状态改变
```

### 按键事件

```c
PDK_MSG_BUTTON_CHANGE       // 按键状态改变
```

按键事件数据结构：
```c
typedef struct {
    uint8_t button_id;
    pdk_msg_button_action_t action;  // CLICK, DOUBLE_CLICK, LONG_START, etc.
} pdk_msg_button_evt_t;
```

### 播放器事件

```c
PDK_MSG_PLAYER_TTS_PLAYING  // TTS 播放中
PDK_MSG_PLAYER_TTS_PAUSED   // TTS 暂停
PDK_MSG_PLAYER_TTS_STOPED   // TTS 停止
```

## 工作队列调用（Invoke）

框架提供了工作队列机制，用于在消息总线线程中执行任务：

### 异步调用

```c
int voice_invoke(pdk_invoke_worker_t worker, void *data, uint32_t len);
```

将任务提交到工作队列异步执行。

**示例：**
```c
static void my_worker(void *data, uint32_t len) {
    // 在消息总线线程中执行
    LOGI("Worker executed");
}

voice_invoke(my_worker, NULL, 0);
```

### 同步调用

```c
int pdk_invoke_sync(pdk_invoke_sync_worker_t worker, void *data,
                      uint32_t len, struct pdk_invoke_rsp *rsp,
                      uint32_t timeout);
```

同步等待任务执行完成并获取返回值。

## 使用建议

### 1. 消息命名虽有 VOICE 前缀，但适用于所有应用

不要被 `PDK_MSG_*` 的命名误导，这些是通用的系统消息：

```c
// ✅ 正确：扫描笔应用也可以使用这些消息
pdk_msg_sub(PDK_MSG_WIFI_CONNECTED, on_wifi_connected, NULL);
pdk_msg_sub(PDK_MSG_BUTTON_CHANGE, on_button_press, NULL);

// ✅ 正确：电动车应用也可以使用
pdk_msg_sub(PDK_MSG_BLE_CONNECT_DONE, on_ble_connected, NULL);
```

### 2. 选择合适的消息域

- 使用现有的系统消息（WIFI、BLE、BUTTON 等）
- 如需自定义消息，使用 `PDK_DOMAIN_APPLICATION` 域

### 3. 注意消息数据生命周期

消息数据会被复制到消息队列，回调函数中收到的是副本：

```c
// ✅ 正确：栈上数据会被复制
struct my_data data = {.value = 123};
pdk_msg_pub(MY_MSG_ID, &data, sizeof(data));

// ❌ 错误：不要传递指针到动态分配的内存
char *str = malloc(100);
pdk_msg_pub(MY_MSG_ID, &str, sizeof(char*));  // 只复制了指针，不是内容
```

### 4. 避免在回调中执行耗时操作

消息回调在消息总线线程中执行，不要阻塞：

```c
// ❌ 错误：阻塞操作
static void on_event(void *unused, uint32_t msg_id, void *data,
                     uint32_t len, void *user_data) {
    k_sleep(K_SECONDS(5));  // 会阻塞消息总线
}

// ✅ 正确：使用 invoke 或创建新线程
static void on_event(void *unused, uint32_t msg_id, void *data,
                     uint32_t len, void *user_data) {
    voice_invoke(do_heavy_work, data, len);  // 异步执行
}
```

## 底层实现

消息框架基于 ebus 模块实现：

- **ebus**：轻量级事件总线，提供发布/订阅机制
- **异步处理**：消息在独立线程中处理，不阻塞发布者
- **队列缓冲**：支持消息队列缓冲，防止消息丢失

详见 `modules/ebus/readme.md`。

## 扩展阅读

- [ebus 模块文档](../../modules/ebus/readme.md)
- [应用开发指南](../development-guide.md)
- [品类适配指南](../category-adaptation.md)
