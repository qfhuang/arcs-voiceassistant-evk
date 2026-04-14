# Audio Card Management Framework (ACMF)

## Context

sunra-e-bike 项目的音频输入输出源多样（内部 ADC/DAC、I2S、蓝牙 A2DP/HFP），但目前没有统一的音频路由抽象层。每条音频路径都是硬编码的——BT audio pump 直接读 I2S RX，Player 直接写 DAC，I2S TX 通过 wakeup callback 获取数据。

此外，各音频源的原生格式各不相同：ADC 为 16kHz/5ch/16bit（ICStream），I2S 可能为 48kHz/mono，BT A2DP 协商出 44.1K/48kHz/stereo。目前缺少统一的格式协商与转换机制。

**目标**：创建一个独立的音频声卡管理中间件 `acmf`（API 前缀 `acmf_`），提供：
- 动态声卡注册/注销
- 运行时声卡能力更新（如蓝牙协议切换时动态变更录音能力）
- 注册时指定优先级 + `acmf_set_priority()` 动态调整
- 引用计数的 card open/close 生命周期
- "default" 名称自动解析到最高优先级 card
- capture 回调模式（自动管理采集线程）
- 同源多目标 fan-out 输出（loopback）
- 统一总线格式配置与自动重采样

**命名约定**：
- 模块层使用 `card`（声卡）概念，与底层设备驱动（如 `lisa_device_get("audio0")`）的 `dev`（设备）概念区分
- API 统一使用 `acmf_` 前缀（Audio Card Management Framework）

## Step 0a: 拷贝计划文档到工程目录

将本计划文件拷贝到工程目录：`docs/superpowers/plans/2026-03-18-audio-manager-plan.md`

## Step 0b: 生成设计文档

在工程目录下创建详细的设计文档，作为后续开发的参考依据。

**输出文件**: `docs/superpowers/specs/2026-03-18-audio-manager-design.md`

文档需包含以下章节：
1. 背景与问题描述
2. 设计目标与约束
3. 架构总览（组件关系图）
4. 核心抽象（类型定义、声卡接口）
5. API 参考（完整的公开接口说明）
6. 优先级与 "default" 解析机制
7. 格式协商与重采样（总线格式配置、声卡适配器格式转换）
8. 声卡适配器规范（DAC/ADC/I2S/BT 各适配器）
9. 集成方案（与现有 player_mgr、bt_manager 的集成）
10. 线程模型与资源预算
11. 使用示例

## Step 1: 文件结构与构建

```
src/middleware/acmf/
├── CMakeLists.txt
├── Kconfig
├── acmf.h                    # 公开 API（声卡注册、card open/close、capture、优先级、格式配置）
├── acmf_types.h              # 类型定义
├── acmf.c                    # 核心逻辑：声卡表、引用计数 open/close、capture 线程、loopback 线程
├── acmf_bt.h                 # BT profile 协调层 API
├── acmf_bt.c                 # BT profile 协调层实现（A2DP/HFP 切换）
├── utils/
│   ├── audio_resample.h      # 重采样工具 API
│   └── audio_resample.c      # 重采样实现（整数倍 + 线性插值）
└── card/
    ├── card_dac.c             # 声卡适配器：内部 DAC（lisa_audio + PA manager）
    ├── card_adc.c             # 声卡适配器：内部 ADC（ISR ring buffer + lisa_audio 录音）
    ├── card_i2s.c             # 声卡适配器：I2S slave RX/TX
    └── card_bt.c              # 声卡适配器：蓝牙（统一 A2DP/HFP，vintf profile）
```

### Kconfig

```kconfig
menu "Audio Card Management Framework"

config ACMF
    bool "Enable Audio Card Management Framework"
    default n

if ACMF

config ACMF_MAX_CARDS
    int "Maximum registered audio cards"
    default 8

config ACMF_MAX_OUTPUTS
    int "Maximum simultaneous output cards"
    default 4

config ACMF_DEFAULT_SAMPLE_RATE
    int "Default bus sample rate (Hz)"
    default 16000

config ACMF_DEFAULT_CHANNELS
    int "Default bus channels"
    default 1

config ACMF_DEFAULT_BITS
    int "Default bus bits per sample"
    default 16

config ACMF_LOOPBACK_STACK_SIZE
    int "Loopback thread stack size"
    default 2048

config ACMF_LOOPBACK_BUF_SAMPLES
    int "Loopback buffer size in samples"
    default 512

config ACMF_CAPTURE_MAX_CBS
    int "Maximum capture callback listeners"
    default 4

config ACMF_CAPTURE_STACK_SIZE
    int "Capture thread stack size"
    default 2048

config ACMF_CAPTURE_BUF_SAMPLES
    int "Capture read buffer size in samples"
    default 512

config ACMF_CARD_ADC
    bool "Enable built-in ADC card adapter"
    default y
    help
      Built-in ADC card adapter. Captures mono channel-0 from ICStream
      5-channel 16 kHz input with optional resampling to bus rate.

config ACMF_CARD_DAC
    bool "Enable built-in DAC card adapter"
    default y
    help
      Built-in DAC card adapter. Wraps lisa_audio playback APIs with
      PA management and optional resampling from bus rate to 16 kHz.

config ACMF_CARD_I2S
    bool "Enable built-in I2S card adapter"
    default y
    help
      Built-in I2S Slave card adapter. Supports both input and output
      with resampling between bus rate and I2S hardware rate.

config ACMF_CARD_BT
    bool "Enable built-in Bluetooth card adapter"
    default y
    help
      Built-in Bluetooth card adapter. Provides A2DP output (48 kHz)
      and HFP input when an HFP connection is active.

config ACMF_BT_PROFILE
    bool "Enable Bluetooth profile switching (A2DP/HFP)"
    default y
    depends on ACMF_CARD_BT
    help
      Bluetooth profile coordination layer. Allows upper layers
      (e.g. bt_manager) to switch between A2DP and HFP profiles.
      The BT card reads the active profile at open time.
endif

endmenu
```

### CMakeLists.txt

```cmake
if(CONFIG_ACMF)

listenai_library_named(audio_manager)

listenai_library_sources(
    acmf.c
)

if(CONFIG_ACMF_CARD_ADC OR CONFIG_ACMF_CARD_DAC OR CONFIG_ACMF_CARD_I2S OR CONFIG_ACMF_CARD_BT)
    listenai_library_sources(utils/audio_resample.c)
endif()

if(CONFIG_ACMF_CARD_ADC)
    listenai_library_sources(card/card_adc.c)
endif()

if(CONFIG_ACMF_CARD_DAC)
    listenai_library_sources(card/card_dac.c)
endif()

if(CONFIG_ACMF_CARD_I2S)
    listenai_library_sources(card/card_i2s.c)
endif()

if(CONFIG_ACMF_CARD_BT)
    listenai_library_sources(card/card_bt.c)
endif()

if(CONFIG_ACMF_BT_PROFILE)
    listenai_library_sources(acmf_bt.c)
endif()

listenai_include_directories(
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/utils
)

endif()
```

### 注册到中间件

- `src/middleware/Kconfig` — 添加 `rsource "acmf/Kconfig"`
- `src/middleware/CMakeLists.txt` — 添加 `add_subdirectory(acmf)`

## Step 2: 类型定义 (`acmf_types.h`)

创建 `src/middleware/acmf/acmf_types.h`

```c
#ifndef ACMF_TYPES_H
#define ACMF_TYPES_H

#include <stdint.h>
#include <stdbool.h>

/* 声卡能力位掩码 — 可运行时变更 */
typedef enum {
    ACMF_CAP_INPUT  = (1 << 0),   /* 可录音/采集 */
    ACMF_CAP_OUTPUT = (1 << 1),   /* 可播放/输出 */
} acmf_cap_t;

/* 声卡配置（open 时传入，同时作为总线格式配置） */
typedef struct acmf_config {
    uint32_t sample_rate;
    uint8_t channels;
    uint8_t bits_per_sample;
} acmf_config_t;

/* 声卡操作接口 */
typedef struct acmf_ops {
    int (*open)(void *ctx, const acmf_config_t *cfg);
    int (*close)(void *ctx);
    int (*write)(void *ctx, const int16_t *data, int samples);
    int (*read)(void *ctx, int16_t *buf, int samples, int timeout_ms);
} acmf_ops_t;

/* 默认声卡名（按优先级自动选择） */
#define ACMF_DEFAULT "default"

/* 前向声明 */
typedef struct acmf_card acmf_card_t;

/* 音频采集回调（注册后由 ACMF 采集线程调度） */
typedef void (*acmf_capture_cb_t)(const int16_t *data, int samples, void *user_data);

/* 声卡能力变更回调（通知上层） */
typedef void (*acmf_caps_changed_cb_t)(acmf_card_t *card,
                                      acmf_cap_t old_caps,
                                      acmf_cap_t new_caps);

#endif /* ACMF_TYPES_H */
```

## Step 3: 公开 API (`acmf.h`)

创建 `src/middleware/acmf/acmf.h`

```c
#ifndef ACMF_H
#define ACMF_H

#include "acmf_types.h"

/* ======== 初始化 / 总线格式 / 全局回调 ======== */
int acmf_init(void);

int acmf_set_format(const acmf_config_t *fmt);
int acmf_get_format(acmf_config_t *fmt);

int acmf_on_caps_changed(acmf_caps_changed_cb_t cb);

/* ======== 声卡注册/注销 ======== */
acmf_card_t *acmf_card_register(const char *name, acmf_cap_t caps,
                              int input_priority, int output_priority,
                              const acmf_ops_t *ops, void *ctx);
int acmf_card_unregister(acmf_card_t *card);

/* ======== 声卡查询 ======== */
acmf_card_t *acmf_card_find(const char *name);
int acmf_card_list(acmf_card_t **cards, int max_count);
const char *acmf_card_get_name(acmf_card_t *card);
acmf_cap_t acmf_card_get_caps(acmf_card_t *card);

/* ======== 运行时能力更新 ======== */
int acmf_card_update_caps(acmf_card_t *card, acmf_cap_t new_caps);

/* ======== Card Open/Close（引用计数） ======== */
/*
 * name 可以是具体声卡名或 ACMF_DEFAULT ("default")。
 * "default" 会自动解析到满足 required_caps 的最高优先级声卡。
 * 已打开的声卡再次 open 时仅增加引用计数。
 */
acmf_card_t *acmf_card_open(const char *name, acmf_cap_t required_caps);
int acmf_card_close(acmf_card_t *card);
bool acmf_card_is_open(acmf_card_t *card);

/* ======== 运行时优先级调整 ======== */
/*
 * 按数组顺序设置优先级（索引0优先级最高）。
 * is_input=true 设置 input_priority，false 设置 output_priority。
 */
int acmf_set_priority(const char *names[], int count, bool is_input);

/* ======== Card 级别写入 ======== */
int acmf_card_write(acmf_card_t *card, const int16_t *data, int samples);

/* ======== Capture 子系统 ======== */
/*
 * 注册 capture 回调后，ACMF 自动创建采集线程，
 * 循环调用 card 的 read() 并分发给所有注册的回调。
 * 最后一个回调注销时自动停止采集线程。
 */
int acmf_card_capture_register(acmf_card_t *card, acmf_capture_cb_t cb,
                               void *user_data);
int acmf_card_capture_unregister(acmf_card_t *card, acmf_capture_cb_t cb,
                                 void *user_data);

/* ======== 回环控制 ======== */
int acmf_loopback_start(acmf_card_t *input,
                       acmf_card_t **outputs, int count);
int acmf_loopback_stop(void);
bool acmf_loopback_active(void);

/* ======== 内置声卡适配器初始化 ======== */
#if defined(CONFIG_ACMF_CARD_DAC)
acmf_card_t *acmf_card_dac_init(void);
#endif
#if defined(CONFIG_ACMF_CARD_ADC)
acmf_card_t *acmf_card_adc_init(void);
#endif
#if defined(CONFIG_ACMF_CARD_I2S)
acmf_card_t *acmf_card_i2s_init(void);
#endif
#if defined(CONFIG_ACMF_CARD_BT)
acmf_card_t *acmf_card_bt_init(void);
#endif

#endif /* ACMF_H */
```

## Step 4: 核心实现 (`acmf.c`)

创建 `src/middleware/acmf/acmf.c`

关键实现要点：
- `acmf_card_t` 结构体：`{ name[32], caps, input_priority, output_priority, ops, ctx, opened, ref_count, in_use }`
- 声卡表：静态数组 `acmf_card_t cards[CONFIG_ACMF_MAX_CARDS]`（默认8）
- **总线格式**：内部状态 `acmf_config_t bus_format`，默认值由 Kconfig 配置（16kHz/1ch/16bit）
- **Card open/close**：引用计数机制，首次 open 调用 `ops->open(ctx, &bus_format)`，后续仅 `ref_count++`；close 时 `ref_count--`，降到 0 时调用 `ops->close(ctx)`
- **"default" 解析**：`resolve_default_unlocked(required_caps)` — 遍历所有已注册声卡，按 `input_priority`（ACMF_CAP_INPUT）或 `output_priority`（ACMF_CAP_OUTPUT）选择最高优先级且 `caps != 0` 的声卡
- `acmf_card_update_caps()` → 更新能力 → 触发 caps_changed 回调通知上层
- `acmf_set_format()` → 保存格式到 `s_acmf.bus_format`，已打开的声卡触发 close→reopen
- `acmf_set_priority()` → 按数组顺序设置 `input_priority` 或 `output_priority`（count - index = priority）
- **Capture 线程**：首个 capture 回调注册时自动创建，最后一个注销时自动停止。线程循环从每个注册的 card 调用 `read()`，然后分发给对应的回调
- **Loopback 线程**：读 input → 写 outputs，仅在 loopback 激活时运行
- 线程安全：mutex 保护声卡表和路由状态

**"default" 解析逻辑：**
```
resolve_default_unlocked(required_caps):
    for each card in cards[]:
        if !in_use or caps == 0 → skip
        if required_caps 且 card 不满足 → skip
        根据 required_caps 选择比较依据:
            ACMF_CAP_INPUT  → 用 input_priority
            ACMF_CAP_OUTPUT → 用 output_priority
            0               → 用 max(input_priority, output_priority)
        取优先级最高者
```

**Card open/close 逻辑：**
```
acmf_card_open(name, required_caps):
    if name == "default":
        card = resolve_default_unlocked(required_caps)
    else:
        card = find_card_by_name(name)
        检查 required_caps 是否满足
    if card 已 opened:
        ref_count++  (不重复调用 ops->open)
    else:
        ops->open(ctx, &bus_format)
        ref_count = 1

acmf_card_close(card):
    ref_count--
    if ref_count == 0:
        ops->close(ctx)
```

**格式应用逻辑：**
```
acmf_set_format(fmt):
    s_acmf.bus_format = *fmt
    for each opened card:
        card->ops->close(card->ctx)
        card->ops->open(card->ctx, &s_acmf.bus_format)
```

## Step 4b: BT Profile 协调层 (`acmf_bt.h` / `acmf_bt.c`)

创建 `src/middleware/acmf/acmf_bt.h` 和 `acmf_bt.c`

**公开 API：**

```c
#ifndef ACMF_BT_H
#define ACMF_BT_H

int acmf_bt_set_profile(int profile);
int acmf_bt_get_profile(void);

#endif /* ACMF_BT_H */
```

**实现要点：**
- 静态变量 `s_bt_profile`，默认 `BT_PROFILE_A2DP`
- `acmf_bt_set_profile()` — bt_manager 在 profile 切换前调用
- `acmf_bt_get_profile()` — card_bt 在 `bt_open()` 时读取
- 受 `CONFIG_ACMF_BT_PROFILE` 条件编译控制

## Step 4c: 重采样工具 (`utils/audio_resample.h` / `utils/audio_resample.c`)

创建 `src/middleware/acmf/utils/audio_resample.h` 和 `audio_resample.c`

**公开 API：**

```c
#ifndef AUDIO_RESAMPLE_H
#define AUDIO_RESAMPLE_H

#include <stdint.h>

typedef struct audio_resampler audio_resampler_t;

/**
 * 创建重采样器
 * 自动选择算法：整数倍 → 零插入+LPF / LPF+抽取；非整数倍 → 线性插值
 */
audio_resampler_t *audio_resample_create(uint32_t in_rate, uint32_t out_rate);

/**
 * 执行重采样（mono int16_t）
 * @return 实际输出样本数，负值表示错误
 */
int audio_resample_process(audio_resampler_t *rs,
                           const int16_t *in, int in_samples,
                           int16_t *out, int out_capacity);

/** 查询输出样本数（用于预分配缓冲区） */
int audio_resample_get_out_samples(audio_resampler_t *rs, int in_samples);

/** 销毁重采样器 */
void audio_resample_destroy(audio_resampler_t *rs);

#endif
```

**实现要点：**
- 内部状态：`in_rate`, `out_rate`, `gcd`, `ratio_num`, `ratio_den`, `is_integer_ratio`, `last_sample`
- 整数倍上采样：零插入 + 简单移动平均 LPF
- 整数倍下采样：LPF + 每 ratio 个取一个
- 非整数倍：线性插值，保存 fractional position 支持分块处理
- `create()` 时分配所有内存，`process()` 无动态分配
- 常见采样率组合覆盖：16k↔48k（整数倍3x）、16k↔8k（整数倍2x）、16k↔44.1k（非整数倍）

## Step 5: 声卡适配器

### 5a: `card/card_dac.c` — 内部 DAC

- 复用 `src/middleware/audio/audio_play.c` 中的 `lisa_device_get("audio0")` 和 `lisa_audio_play_write()`
- `open()` → `pa_manager_refresh(PA_MGR_ON, LS_PA_FOREVER, "acmf_dac")` 开启功放；检查 `cfg->sample_rate`，DAC 硬件固定 16kHz，不匹配时创建 `audio_resampler_t`（bus→16kHz）
- `close()` → `pa_manager_refresh(PA_MGR_OFF, LS_PA_BASE_TIME, "acmf_dac")` 关闭功放（延时关断）；销毁重采样器（如有）
- `write()` → 若有重采样器则先转换（动态扩容 rs_buf），再 `lisa_audio_play_write(dev, data, samples)`
- `read()` → 返回 `-ENOTSUP`
- 能力：`ACMF_CAP_OUTPUT`
- 优先级：`input_priority=0, output_priority=10`
- **初始化**：`acmf_card_dac_init()` → `acmf_card_register("dac", ACMF_CAP_OUTPUT, 0, 10, &s_dac_ops, &s_dac_ctx)`

### 5b: `card/card_adc.c` — 内部 ADC

- 复用 `lisa_audio_register_callback()` 的录音回调机制
- **ISR 安全 ring buffer**：4096 samples 的循环缓冲区，ISR 回调从 5ch interleaved 数据中提取 ch0 mono 写入 ring buffer
- `open()` → 分配 ring buffer + mutex + 注册 `lisa_audio_register_callback(dev, adc_audio_cb, ctx)`；总线格式非 16kHz 时创建重采样器 + 预分配 rs_raw_buf
- `close()` → `lisa_audio_unregister_callback()` + 释放所有资源
- `read()` → 从 ring buffer 读取；若有重采样器则先读 raw 再 resample
- `write()` → 返回 `-ENOTSUP`
- 能力：`ACMF_CAP_INPUT`
- 优先级：`input_priority=10, output_priority=0`
- **初始化**：`acmf_card_adc_init()` → `acmf_card_register("adc", ACMF_CAP_INPUT, 10, 0, &s_adc_ops, &s_adc_ctx)`
- **注意**：录音数据来自 CP 核间 ICStream，5通道 16bit。适配器内部始终 5ch→1ch（ISR 中取 ch0）。

### 5c: `card/card_i2s.c` — I2S Slave RX/TX

- 复用 `i2s_slave_get_device()`（extern 声明）获取 I2S slave 设备
- `open()` → 获取 I2S 设备；总线格式与 I2S 硬件格式（默认 16kHz）不匹配时创建双向重采样器（`rs_in` I2S→bus + `rs_out` bus→I2S）和共享 temp buffer
- I2S TX: `write()` → 可选 resample (bus→I2S) → `lisa_i2s_write(dev, data, cnt, timeout)` (uint32_t* 格式)
- I2S RX: `read()` → `lisa_i2s_read(dev, &buf, &len, timeout)` → 从 DMA buffer 拷贝 → 可选 resample (I2S→bus)
- 能力：`ACMF_CAP_INPUT | ACMF_CAP_OUTPUT`
- 优先级：`input_priority=5, output_priority=5`
- **初始化**：`acmf_card_i2s_init()` → `acmf_card_register("i2s", ACMF_CAP_INPUT | ACMF_CAP_OUTPUT, 5, 5, &s_i2s_ops, &s_i2s_ctx)`
- **注意**：`lisa_i2s_read()` 返回的 DMA buffer 必须立即拷贝

### 5d: `card/card_bt.c` — 蓝牙统一声卡

- **初始注册能力为 `0`**（无能力，BT 未连接状态）
- bt_manager 在 BT 连接/断连时调用 `acmf_card_update_caps()` 更新能力
- **A2DP 模式**（profile=0）：
  - `open()` → `bt_vintf_set_encode_mode(true)` + `vintf_profile_open(PLAYBACK)` + 信号量同步等待（5s 超时）
  - `write()` → 可选 resample (bus→48kHz) → `vintf_playback_write(data, len)`
  - `read()` → 返回 `-ENOTSUP`
- **HFP 模式**（profile=1）：
  - `open()` → `vintf_profile_open(CAPTURE)` + HFP ring buffer（3200 samples ≈ 200ms@16kHz）+ 信号量
  - `write()` → 可选 resample (bus→16kHz) → `vintf_playback_write()`
  - `read()` → 从 HFP ring buffer 读取，通过 `hfp_capture_cb` 填充
  - HFP capture callback 由 vintf 调用，将下行音频写入 ring buffer
- `close()` → `vintf_profile_close()` + 释放所有资源
- profile 读取：`open()` 时从 `acmf_bt_get_profile()` 获取快照
- 优先级：`input_priority=20, output_priority=20`（高于 DAC/ADC 的 10）
- **初始化**：`acmf_card_bt_init()` → `acmf_card_register("bluetooth", 0, 20, 20, &s_bt_ops, &s_bt_ctx)`

## Step 6: 集成现有代码

### 6a: 修改 `src/middleware/audio/audio_play.c`

```c
// 改前：
int ret = lisa_audio_play_write(audio_dev, (int16_t *)data, size / 2);

// 改后（条件编译）：
#ifdef CONFIG_ACMF
    acmf_card_t *card = acmf_card_open("default", ACMF_CAP_OUTPUT);
    int ret = acmf_card_write(card, (int16_t *)data, size / 2);
#else
    int ret = lisa_audio_play_write(audio_dev, (int16_t *)data, size / 2);
#endif
```

### 6b: 修改 `src/middleware/bt_manager/bt_manager.c`

- **移除** `audio_pump_task()` 函数体，改为通过 `acmf_loopback_start()` 实现
- BT 连接时：`acmf_bt_set_profile()` 设置 profile → `acmf_card_update_caps()` 更新 BT 能力
- BT 断连时：`acmf_card_update_caps(bt_card, 0)` 移除所有能力

### 6c: sunra-e-bike `main.c` 初始化

在 `main()` 中添加：
```c
acmf_init();

/* 设置总线格式 */
acmf_config_t fmt = {
    .sample_rate = 16000,
    .channels = 1,
    .bits_per_sample = 16,
};
acmf_set_format(&fmt);

/* 初始化内置声卡适配器 */
acmf_card_dac_init();
acmf_card_adc_init();
acmf_card_i2s_init();
acmf_card_bt_init();

/* 可选：动态调整优先级 */
const char *out_priority[] = {"bluetooth", "i2s", "dac"};
const char *in_priority[]  = {"bluetooth", "i2s", "adc"};
acmf_set_priority(out_priority, 3, false);
acmf_set_priority(in_priority, 3, true);
```

## 关键文件清单

| 操作 | 文件路径 |
|------|---------|
| 新建 | `docs/superpowers/plans/2026-03-18-audio-manager-plan.md` |
| 新建 | `docs/superpowers/specs/2026-03-18-audio-manager-design.md` |
| 新建 | `src/middleware/acmf/acmf_types.h` |
| 新建 | `src/middleware/acmf/acmf.h` |
| 新建 | `src/middleware/acmf/acmf.c` |
| 新建 | `src/middleware/acmf/acmf_bt.h` |
| 新建 | `src/middleware/acmf/acmf_bt.c` |
| 新建 | `src/middleware/acmf/utils/audio_resample.h` |
| 新建 | `src/middleware/acmf/utils/audio_resample.c` |
| 新建 | `src/middleware/acmf/card/card_dac.c` |
| 新建 | `src/middleware/acmf/card/card_adc.c` |
| 新建 | `src/middleware/acmf/card/card_i2s.c` |
| 新建 | `src/middleware/acmf/card/card_bt.c` |
| 新建 | `src/middleware/acmf/Kconfig` |
| 新建 | `src/middleware/acmf/CMakeLists.txt` |
| 修改 | `src/middleware/Kconfig` — 添加 rsource |
| 修改 | `src/middleware/CMakeLists.txt` — 添加 subdirectory |
| 修改 | `src/middleware/audio/audio_play.c` — 条件编译走 ACMF |
| 修改 | `src/middleware/bt_manager/bt_manager.c` — 移除 audio_pump，改用 ACMF |
| 修改 | `apps/sunra-e-bike/main.c` — 初始化 ACMF 和声卡适配器 |
| 参考 | `src/middleware/audio/pa_manager.h` — DAC 适配器复用 |
| 参考 | `arcs-sdk/drivers/lisa_audio/lisa_audio.h` — HAL API |
| 参考 | `arcs-sdk/drivers/lisa_i2s/lisa_i2s.h` — I2S HAL API |

## 验证方案

1. **编译验证**：`./build.sh -S ./apps/sunra-e-bike` 编译通过
2. **基本路由**：启动后检查日志，确认 card 注册成功（ADC input_pri=10，DAC output_pri=10，BT caps=0）
3. **Card open/close**：`acmf_card_open("default", ACMF_CAP_OUTPUT)` 解析到 DAC（最高 output_priority 且 caps 匹配）
4. **引用计数**：多次 open 同一 card → ref_count 递增 → 多次 close 后才真正关闭
5. **BT 自动切换**：连接蓝牙 → `acmf_card_update_caps(bt_card, ACMF_CAP_OUTPUT)` → "default" 解析到 BT（priority 20 > DAC 10）→ 断开 → caps=0 → "default" 回退到 DAC
6. **Capture 回调**：注册 capture → 自动创建采集线程 → 注销最后一个 → 自动停止线程
7. **Loopback**：I2S RX → DAC loopback → 确认外部音频通过板载喇叭播放
8. **命名一致性**：确认所有 API 使用 `acmf_` 前缀，Kconfig 使用 `ACMF_*`
9. **重采样覆盖**：确认重采样 API 覆盖已知采样率组合（16k↔48k, 16k↔8k, 16k↔44.1k）
10. **条件编译**：关闭各 card 开关后编译通过，仅编译启用的适配器
