# ACMF 框架重构设计

## 概述

重构 ACMF（Audio Card Management Framework），将全局统一格式配置模式改为 per-handle 格式配置模式。每个声卡实例在 open 时指定格式，框架在 handle 层统一处理重采样，声卡适配器只做原始硬件 I/O。

## 动机

当前设计的问题：
- `acmf_set_format()` 设置全局 bus_format，所有声卡被迫使用同一格式
- 改变格式时所有已打开声卡被 close 再 open，影响全局
- 重采样逻辑分散在各声卡适配器中，代码重复

重构目标：
- 格式在 open 声卡时由调用者指定
- 同一声卡可被不同格式多次 open（多实例）
- 重采样逻辑统一在 handle 层，适配器大幅简化

## 核心数据模型

### 声卡注册层（`acmf_card_t`）

全局唯一，描述硬件能力：

```c
/* 声卡硬件能力描述 */
typedef struct acmf_hw_config {
    uint32_t sample_rate;       /* 硬件固定采样率，如 16000, 48000 */
    uint8_t channels;           /* 硬件通道数 */
    uint8_t bits_per_sample;    /* 硬件位宽 */
} acmf_hw_config_t;

/* 声卡操作接口——只做原始硬件 I/O */
typedef struct acmf_ops {
    int (*open)(void *ctx);
    void (*close)(void *ctx);
    int (*write)(void *ctx, const int16_t *data, int samples);
    int (*read)(void *ctx, int16_t *buf, int samples, int timeout_ms);
    int (*get_hw_config)(void *ctx, acmf_hw_config_t *cfg);
    /* 回调模式注册（可选，NULL 表示用 read 轮询模式） */
    int (*set_capture_cb)(void *ctx,
                          void (*cb)(const int16_t *data, int samples, void *arg),
                          void *arg);
} acmf_ops_t;

struct acmf_card {
    char name[32];
    acmf_cap_t caps;
    int input_priority;
    int output_priority;
    const acmf_ops_t *ops;
    void *ctx;
    int ref_count;
    bool in_use;
    acmf_handle_t *handles;    /* 挂在此卡上的 handle 链表头 */
};
```

关键变化：
- `ops->open()` 不再接收格式参数，只打开硬件
- 新增 `ops->get_hw_config()` 让声卡上报硬件格式
- 新增 `ops->set_capture_cb()` 支持回调模式采集
- 声卡适配器不再管理 resampler

### 实例句柄层（`acmf_handle_t`）

每次 open 创建，包含格式转换状态：

```c
typedef struct acmf_handle {
    acmf_card_t *card;              /* 指向声卡 */
    acmf_config_t format;           /* 用户请求的格式 */
    acmf_hw_config_t hw_config;     /* 声卡的硬件格式（open 时获取） */
    audio_resampler_t *wr_resampler; /* 写方向: 用户格式 → 硬件格式 */
    audio_resampler_t *rd_resampler; /* 读方向: 硬件格式 → 用户格式 */
    acmf_capture_cb_t capture_cb;   /* 应用层 capture 回调 */
    void *capture_user_data;
    bool is_proxy;                  /* 是否为 default proxy */
    acmf_cap_t required_caps;       /* proxy 用：所需能力 */
    struct acmf_handle *next;       /* 同一声卡的 handle 链表 */
} acmf_handle_t;
```

## API 设计

### 移除的 API

```c
int acmf_set_format(const acmf_config_t *fmt);   // 删除
int acmf_get_format(acmf_config_t *fmt);          // 删除
```

### 完整 API

命名约定：`acmf_card_*` 操作声卡注册层（全局），`acmf_handle_*` 操作实例句柄。

```c
/* ==== 初始化 ==== */
int acmf_init(void);

/* ==== 声卡管理（acmf_card_*） ==== */
acmf_card_t *acmf_card_register(const char *name, acmf_cap_t caps,
                                int input_priority, int output_priority,
                                const acmf_ops_t *ops, void *ctx);
int acmf_card_unregister(acmf_card_t *card);
acmf_card_t *acmf_card_find(const char *name);
int acmf_card_list(acmf_card_t **cards, int max_count);
const char *acmf_card_get_name(acmf_card_t *card);
acmf_cap_t acmf_card_get_caps(acmf_card_t *card);
int acmf_card_update_caps(acmf_card_t *card, acmf_cap_t new_caps);
int acmf_card_set_priority(const char *names[], int count, bool is_input);

/* ==== 句柄操作（acmf_handle_*） ==== */
acmf_handle_t *acmf_handle_open(const char *name, acmf_cap_t required_caps,
                                const acmf_config_t *fmt);
int acmf_handle_close(acmf_handle_t *handle);
int acmf_handle_write(acmf_handle_t *handle, const int16_t *data, int samples);
int acmf_handle_read(acmf_handle_t *handle, int16_t *buf, int samples,
                     int timeout_ms);
int acmf_handle_capture_register(acmf_handle_t *handle, acmf_capture_cb_t cb,
                                 void *user_data);
int acmf_handle_capture_unregister(acmf_handle_t *handle);

/* ==== Loopback ==== */
int acmf_loopback_start(acmf_handle_t *input,
                        acmf_handle_t **outputs, int count);
int acmf_loopback_stop(void);
bool acmf_loopback_active(void);

/* ==== BT ==== */
int acmf_bt_register(void);
int acmf_bt_unregister(void);
int acmf_bt_set_profile(int profile);
```

## 声卡引用计数与多实例

声卡硬件只需 open/close 一次，多个 handle 共享：

```
acmf_handle_open("dac", OUTPUT, {48kHz})  → card ref_count 0→1, 调用 ops->open()
acmf_handle_open("dac", OUTPUT, {16kHz})  → card ref_count 1→2, 不再调 ops->open()
acmf_handle_close(handle2)                → card ref_count 2→1
acmf_handle_close(handle1)                → card ref_count 1→0, 调用 ops->close()
```

每个 handle open 时：
1. 增加声卡 ref_count，首次则调 `ops->open()`
2. 调 `ops->get_hw_config()` 获取硬件格式
3. 对比用户请求格式与硬件格式：
   - 采样率不同 → 创建 resampler
   - 相同 → resampler 为 NULL（零开销直通）
4. 通道数不同 → 创建通道转换器（mono↔stereo）

## I/O 数据流

**写入：**
```
应用数据(用户格式) → handle resampler → 通道转换 → ops->write(硬件格式)
```

**读取（轮询模式）：**
```
ops->read(硬件格式) → handle resampler → 通道转换 → 应用数据(用户格式)
```

**采集（回调模式）：**
```
声卡驱动回调(硬件格式) → 加锁快照 handle 链表 → 解锁
                        → 遍历快照中注册了 capture 的 handle
                        → 各自 resampler + 通道转换 → 各自应用层 callback(用户格式)
```

驱动回调在线程上下文（非 ISR），可安全做重采样。

**线程安全：** 驱动回调中遍历 handle 链表时，可能有并发的 open/close 修改链表。采用 snapshot 方式处理：回调进入时加锁拷贝当前 handle 链表快照，解锁后基于快照做重采样和分发，避免长时间持锁阻塞 open/close 操作。

## Default Proxy 机制

### 创建

`acmf_handle_open(ACMF_DEFAULT, caps, fmt)` 时：
1. 按优先级找到最佳声卡
2. 创建 handle，标记 `is_proxy = true`，记住 `required_caps` 和 `fmt`
3. 在目标声卡上正常挂载（ref_count++、创建 resampler）

### 自动切换

当 `acmf_card_update_caps()` 触发时：
1. 遍历所有 handle，找到 `is_proxy == true` 的
2. 重新 resolve 最佳声卡
3. 如果目标变了：
   - 从旧声卡摘除 handle（ref_count--，销毁 resampler）
   - 挂到新声卡（ref_count++，用 handle->fmt 重新创建 resampler）
   - 如果新声卡 open 失败，回退到旧声卡

应用层持有的 `acmf_handle_t *` 不变，完全透明。

## BT Profile 切换

BT 切换 profile 后硬件格式改变（A2DP: 48kHz stereo → HFP: 16kHz mono）。

处理流程在 `acmf_card_update_caps()` 内部自动完成：
1. 更新 caps
2. 对该卡所有 handle 重新调 `ops->get_hw_config()`
3. 如果硬件格式变了，销毁旧 resampler，创建新 resampler
4. 刷新 default proxy 路由

不需要额外 API。

## Loopback

保持独立线程模式：

```
loopback 线程:
    loop:
        acmf_handle_read(input, buf, samples, timeout)
        for each output:
            acmf_handle_write(output, buf, samples)
```

**约束：** 所有 loopback 的 input 和 output handle 必须使用相同格式 open，否则 `acmf_loopback_start()` 返回失败。

## 声卡适配器简化

重构后各适配器删除所有 resampler 代码，只做硬件 I/O：

| 适配器 | open/close | I/O | get_hw_config | set_capture_cb |
|--------|-----------|-----|---------------|----------------|
| **card_dac.c** | DAC 硬件初始化/关闭 | `write()` 直接调 lisa_audio | `{16000, 1, 16}` | N/A |
| **card_adc.c** | 启动/停止 ADC 采集 | N/A | `{16000, 1, 16}` | 注册驱动回调 |
| **card_i2s.c** | I2S 硬件控制 | `read()` / `write()` 原始 I/O | 返回 I2S 配置参数 | 可选 |
| **card_bt.c** | BT 音频通道管理 | `read()` / `write()` | A2DP: `{48000, 2, 16}`, HFP: `{16000, 1, 16}` | HFP 时注册回调 |

## 调用者迁移

### pdk_player_comm.c

```c
// 旧
static acmf_card_t *card = NULL;
card = acmf_card_open(ACMF_DEFAULT, ACMF_CAP_OUTPUT);
acmf_card_write(card, data, size);

// 新
static acmf_handle_t *handle = NULL;
acmf_config_t fmt = {.sample_rate = 16000, .channels = 1, .bits_per_sample = 16};
handle = acmf_handle_open(ACMF_DEFAULT, ACMF_CAP_OUTPUT, &fmt);
acmf_handle_write(handle, data, size);
```

### app_wakeup.c

```c
// 旧
acmf_card_t *adc = acmf_card_open("adc", ACMF_CAP_INPUT);
acmf_card_capture_register(adc, capture_cb, user_data);

// 新
acmf_config_t fmt = {.sample_rate = 16000, .channels = 1, .bits_per_sample = 16};
acmf_handle_t *adc = acmf_handle_open("adc", ACMF_CAP_INPUT, &fmt);
acmf_handle_capture_register(adc, capture_cb, user_data);
```

## Kconfig 变更

移除：
- `ACMF_DEFAULT_SAMPLE_RATE`
- `ACMF_DEFAULT_CHANNELS`
- `ACMF_DEFAULT_BITS`
- `ACMF_CAPTURE_MAX_CBS`（不再需要全局 capture 上限）
- `ACMF_CAPTURE_STACK_SIZE`（不再有共享 capture 线程）

保留：
- `ACMF_MAX_CARDS`
- `ACMF_MAX_OUTPUTS`
- `ACMF_LOOPBACK_STACK_SIZE`
- `ACMF_LOOPBACK_BUF_SAMPLES`
- `ACMF_CARD_ADC` / `ACMF_CARD_DAC` / `ACMF_CARD_I2S` / `ACMF_CARD_BT`
- `ACMF_BT_PROFILE`

新增：
- `ACMF_MAX_HANDLES` — handle 池大小（默认 16）
- `ACMF_CAPTURE_BUF_SAMPLES` — 保留，用于回调模式的缓冲区大小
