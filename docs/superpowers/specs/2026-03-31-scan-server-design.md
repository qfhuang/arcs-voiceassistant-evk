# scan_server 设计文档

## 概述

scan_server 是扫描笔业务的核心服务模块，封装 OCR → TTS → Translation 完整算法调用链条。采用单线程状态机架构，通过 PDK 消息总线与应用层交互，支持中断和重启控制。

## 目标

1. 封装扫描笔完整业务流程：图像采集 → OCR 识别 → TTS 原文播报 → 翻译 → TTS 译文播报
2. 提供基于 PDK 消息的控制接口（启动、中断、重启）
3. 保证算法单线程运行，每个算法使用完毕立即清理资源
4. 将 OCR 和翻译结果存储到 app_datas，供应用层访问
5. 通过消息通知应用层各阶段状态变化

## 架构设计

### 整体架构

```
应用层
  ↓ (PDK_MSG_SCAN_START)
scan_server (单线程状态机)
  ↓
摄像头驱动 → acomp_cv (OCR) → acomp_xtts (TTS) → acomp_translation → acomp_xtts (TTS)
  ↓
app_datas (存储结果)
  ↓ (状态消息)
应用层
```

### 核心组件

1. **scan_server 任务**：独立 FreeRTOS 任务，运行状态机
2. **消息订阅**：订阅 `PDK_MSG_SCAN_START` 和 `PDK_MSG_SCAN_ABORT`
3. **状态机**：管理扫描流程的状态转换
4. **算法封装**：调用 arcs-sdk 算法接口（cv、xtts、translation）
5. **结果存储**：将 OCR 和翻译结果写入 app_datas

## 消息定义

### 新增消息域

```c
PDK_DOMAIN_SCAN = 15,  // 扫描域
```

### 消息列表

| 消息 ID | 说明 | 数据 |
|---------|------|------|
| `PDK_MSG_SCAN_START` | 启动扫描流程 | 无 |
| `PDK_MSG_SCAN_ABORT` | 中断当前扫描 | 无 |
| `PDK_MSG_SCAN_OCR_RESULT` | OCR 识别完成 | OCR 文本（字符串） |
| `PDK_MSG_SCAN_TTS_ORIGINAL_START` | 开始播报原文 | 无 |
| `PDK_MSG_SCAN_TTS_ORIGINAL_DONE` | 原文播报完成 | 无 |
| `PDK_MSG_SCAN_TRANSLATION_RESULT` | 翻译完成 | 翻译文本（字符串） |
| `PDK_MSG_SCAN_TTS_TRANSLATED_START` | 开始播报译文 | 无 |
| `PDK_MSG_SCAN_TTS_TRANSLATED_DONE` | 译文播报完成 | 无 |
| `PDK_MSG_SCAN_COMPLETED` | 扫描流程完成 | 无 |
| `PDK_MSG_SCAN_ERROR` | 扫描错误 | 错误码（int32_t） |

## 状态机设计

### 状态定义

```c
typedef enum {
    SCAN_STATE_IDLE,                  // 空闲状态
    SCAN_STATE_SCANNING,              // 图像采集 + OCR 识别中
    SCAN_STATE_OCR_DONE,              // OCR 完成，准备 TTS
    SCAN_STATE_TTS_ORIGINAL,          // TTS 合成原文中
    SCAN_STATE_TTS_ORIGINAL_PLAYING,  // 原文播放中（预留）
    SCAN_STATE_TRANSLATING,           // 翻译中
    SCAN_STATE_TRANSLATION_DONE,      // 翻译完成，准备 TTS
    SCAN_STATE_TTS_TRANSLATED,        // TTS 合成译文中
    SCAN_STATE_TTS_TRANSLATED_PLAYING,// 译文播放中（预留）
    SCAN_STATE_DONE,                  // 流程完成
    SCAN_STATE_ERROR,                 // 错误状态
} scan_state_t;
```

### 状态转换流程

```
IDLE
  ↓ (收到 PDK_MSG_SCAN_START)
SCANNING
  - 调用 video_camera_capture_photo() 获取图像
  - 调用 acomp_cv_prepare() 初始化 CV
  - 调用 acomp_cv_stream_tx_buffer_submit() 发送图像
  - 等待 CV_CB_EVENT_OCR_RESULT 回调
  ↓ (OCR 完成)
OCR_DONE
  - 调用 acomp_cv_do_cleanup() 清理 CV 资源
  - 存储 OCR 结果到 app_datas.scan_ocr_text
  - 发送 PDK_MSG_SCAN_OCR_RESULT
  ↓
TTS_ORIGINAL
  - 发送 PDK_MSG_SCAN_TTS_ORIGINAL_START
  - 调用 acomp_xtts_do_prepare() 初始化 XTTS
  - 调用 acomp_xtts_synth_text() 合成原文
  - 等待 XTTS_CB_EVENT_STATUS (PCM_END)
  - PCM 数据回调暂时为空（TODO: 后续对接播放器）
  ↓ (TTS 合成完成)
TTS_ORIGINAL_PLAYING
  - 调用 acomp_xtts_do_cleanup() 清理 XTTS 资源
  - 发送 PDK_MSG_SCAN_TTS_ORIGINAL_DONE
  ↓
TRANSLATING
  - 调用 acomp_translation_do_prepare() 初始化翻译
  - 调用 acomp_translation_set_res_type() 设置翻译方向
  - 调用 acomp_translation_translate() 执行翻译
  - 等待 TRANS_CB_EVENT_RESULT 回调
  ↓ (翻译完成)
TRANSLATION_DONE
  - 调用 acomp_translation_do_cleanup() 清理翻译资源
  - 存储翻译结果到 app_datas.scan_translation_text
  - 发送 PDK_MSG_SCAN_TRANSLATION_RESULT
  ↓
TTS_TRANSLATED
  - 发送 PDK_MSG_SCAN_TTS_TRANSLATED_START
  - 调用 acomp_xtts_do_prepare() 初始化 XTTS
  - 调用 acomp_xtts_synth_text() 合成译文
  - 等待 XTTS_CB_EVENT_STATUS (PCM_END)
  - PCM 数据回调暂时为空（TODO: 后续对接播放器）
  ↓ (TTS 合成完成)
TTS_TRANSLATED_PLAYING
  - 调用 acomp_xtts_do_cleanup() 清理 XTTS 资源
  - 发送 PDK_MSG_SCAN_TTS_TRANSLATED_DONE
  ↓
DONE
  - 发送 PDK_MSG_SCAN_COMPLETED
  ↓
IDLE
```

### 中断处理机制

- 设置全局标志位 `abort_flag`
- 收到 `PDK_MSG_SCAN_ABORT` 时设置 `abort_flag = true`
- 每个状态完成后检查 `abort_flag`
- 如果 `abort_flag == true`：
  1. 立即清理当前算法资源
  2. 发送 `PDK_MSG_SCAN_ERROR` (错误码: ABORTED)
  3. 跳转到 IDLE 状态
  4. 重置 `abort_flag = false`

## 数据结构设计

### app_datas 扩展

在 `src/category/comm/app_datas.h` 中新增字段：

```c
struct app_datas {
    // ... 现有字段 ...

    // 扫描笔相关
    char scan_ocr_text[512];         // OCR 识别的原文
    char scan_translation_text[512]; // 翻译后的文本
};
```

### scan_server 内部状态

```c
typedef struct {
    scan_state_t state;              // 当前状态
    bool abort_flag;                 // 中断标志

    // 同步信号量
    SemaphoreHandle_t cv_done_sem;   // CV OCR 完成信号
    SemaphoreHandle_t xtts_done_sem; // XTTS 完成信号
    SemaphoreHandle_t trans_done_sem;// Translation 完成信号

    // 临时缓冲区
    uint8_t *image_buffer;           // 图像缓冲区
    size_t image_size;               // 图像大小
    char ocr_result[512];            // OCR 结果缓冲
    char translation_result[512];    // 翻译结果缓冲

    // 任务句柄
    TaskHandle_t task_handle;        // scan_server 任务句柄
} scan_server_ctx_t;
```

## 接口设计

### 初始化接口

```c
/**
 * @brief 初始化 scan_server
 * @return 0 成功, 其他失败
 */
int scan_server_init(void);
```

### 内部接口（不对外暴露）

```c
// 状态机任务
static void scan_server_task(void *arg);

// 消息处理
static void on_scan_start(void *data, uint32_t len, void *user_data);
static void on_scan_abort(void *data, uint32_t len, void *user_data);

// 算法回调
static void cv_event_handler(uint32_t event, void *event_data, uint32_t event_data_len, void *priv);
static void xtts_event_handler(uint32_t event, void *event_data, uint32_t event_data_len, void *priv);
static void translation_event_handler(uint32_t event, void *event_data, uint32_t event_data_len, void *priv);

// 状态处理函数
static int handle_state_scanning(scan_server_ctx_t *ctx);
static int handle_state_ocr_done(scan_server_ctx_t *ctx);
static int handle_state_tts_original(scan_server_ctx_t *ctx);
static int handle_state_translating(scan_server_ctx_t *ctx);
static int handle_state_translation_done(scan_server_ctx_t *ctx);
static int handle_state_tts_translated(scan_server_ctx_t *ctx);
static int handle_state_done(scan_server_ctx_t *ctx);

// 清理函数
static void cleanup_cv(void);
static void cleanup_xtts(void);
static void cleanup_translation(void);
```

## 算法调用细节

### OCR (acomp_cv)

参考：`arcs-sdk/samples/algorithms/spv` 和 `/media/oem/Data1/project/arcs/taoyun/arcs_taoyun/arcs-sdk/components/lis_algo/lis_ocr.c`

#### 图像采集流程（基于摄像头驱动）

```c
// 1. 初始化摄像头（在 scan_server_init 中完成）
lisa_device_t *camera_dev = lisa_device_get("camera");
lisa_camera_config_t cam_cfg = {
    .hw_config = {
        .mclk_pad = CAMERA_MCLK_PAD,
        .mclk_pin = CAMERA_MCLK_PIN,
        .pwdn_gpio_dev = lisa_device_get("gpiob"),
        .pwdn_pin = CAMERA_PWDN_PIN,
        .pwdn_delay_us = 1,
        .xclk_delay_us = 1,
        .i2c_dev = lisa_device_get("i2c1"),
    },
    .xclk_freq_hz = 25000000,  // 25MHz
    .fb_count = 3,
    .enable_hmirror = false,
    .enable_vflip = false,
    .enable_colorbar = false,
};
lisa_camera_setup(camera_dev, &cam_cfg);

lisa_camera_bus_config_t bus_cfg = {
    .bus_type = LISA_CAMERA_BUS_SPI,
    .config.spi = {
        .spi_dev = lisa_device_get("spi0"),
        .spi_freq = 0,
        .spi_mode = 1,          // CPOL=0, CPHA=1
        .spi_bit_order = 1,     // LSB first
        .cs_gpio = lisa_device_get("gpioa"),
        .cs_pin = SPI_CAM_CS_PIN,
    },
    .dma_channel = 0,
    .pixel_format = LISA_CAMERA_PIXFMT_GRAY,
    .width = 96,   // OCR_IMG_WIDTH
    .height = 240, // OCR_IMG_HEIGHT
};
lisa_camera_attach_bus(camera_dev, &bus_cfg);

// 2. 初始化 CV 算法
acomp_cv_init();
acomp_cv_add_callback(CV_CB_EVENT_OCR_RESULT | CV_CB_EVENT_STATUS | CV_CB_EVENT_FRAME_DONE,
                      cv_event_handler, NULL);

// 3. 准备 CV 资源（cutline + OCR 模型）
acomp_ipc_prepare_t *prepare = malloc(sizeof(acomp_ipc_prepare_t) + sizeof(acomp_res_item_t) * 3);
prepare->number = 3;

// Stitch 模型（无需外部资源）
prepare->item[0].index = 0;

// Cutline 模型（优先 Flash，回退 eMMC）
prepare->item[1].index = 1;
void *cutline_addr = resmgr_get_item(RES_CV_CUTLINE, &cutline_size);
if (cutline_addr) {
    prepare->item[1].attr.hdr.storage = 0;  // Flash
    prepare->item[1].addr = (uint32_t)cutline_addr;
    prepare->item[1].size = cutline_size;
} else {
    prepare->item[1].attr.hdr.storage = 1;  // eMMC
    prepare->item[1].addr = CONFIG_ACOMP_CV_RES_CUTLINE_EMMC_ADDR;
    prepare->item[1].size = CONFIG_ACOMP_CV_RES_CUTLINE_SIZE;
}

// OCR 模型（eMMC）
prepare->item[2].index = 2;
prepare->item[2].attr.hdr.storage = 1;  // eMMC
prepare->item[2].addr = CONFIG_ACOMP_CV_RES_OCR_EMMC_ADDR;
prepare->item[2].size = CONFIG_ACOMP_CV_RES_OCR_SIZE;

acomp_cv_prepare(prepare);
free(prepare);

// 4. 初始化 CV 流通道
acomp_stream_chn_create_desc_t desc = {
    .cname = "stream.cv_image",
    .direction = ACOMP_STREAM_DIRECTION_M2R,  // CP → AP
    .index = 0,
    .buffer_size = 20,  // 帧头大小：5 * sizeof(uint32_t)
    .num_descs = 4,
    .kick_policy = 1,
};
acomp_cv_stream_ch_enable(0, &desc);

// 5. 启动扫描（在 SCANNING 状态）
acomp_cv_start();
lisa_camera_start(camera_dev);

// 6. 采集图像并发送（循环）
while (scanning) {
    lisa_camera_fb_t *fb = NULL;
    int ret = lisa_camera_capture(camera_dev, &fb);
    if (ret == 0 && fb != NULL) {
        // 跳过第一帧（摄像头数据不稳定）
        if (first_frame) {
            first_frame = false;
            lisa_camera_release_fb(camera_dev, fb);
            continue;
        }

        // 发送帧头到 AP 侧（零拷贝，只传地址）
        uint32_t fb_addr = (uint32_t)(uintptr_t)fb->buf;
        uint32_t status = (frame_id == 0) ? 0 : 1;  // BEGIN : CONTINUE

        uint8_t *hdr_buf = acomp_cv_stream_tx_buffer_alloc(0, &buf_size, &desc_idx);
        uint32_t *hdr = (uint32_t *)hdr_buf;
        hdr[0] = status;
        hdr[1] = frame_id;
        hdr[2] = fb->width;
        hdr[3] = fb->height;
        hdr[4] = fb_addr;

        acomp_cv_stream_tx_buffer_submit(0, hdr_buf, 20, desc_idx);

        // 保存 FB 到 pending 队列，等待 CV_CB_EVENT_FRAME_DONE 后释放
        pending_fb_push(fb);
        frame_id++;
    }
}

// 7. 停止扫描
lisa_camera_stop(camera_dev);

// 发送 END 帧
uint8_t *hdr_buf = acomp_cv_stream_tx_buffer_alloc(0, &buf_size, &desc_idx);
uint32_t *hdr = (uint32_t *)hdr_buf;
hdr[0] = 2;  // CV_STATUS_END
hdr[1] = 0;
hdr[2] = 96;
hdr[3] = 240;
hdr[4] = 0;  // fb_addr = 0 表示无像素数据
acomp_cv_stream_tx_buffer_submit(0, hdr_buf, 20, desc_idx);

// 释放所有 pending FB
pending_fb_release_all();

acomp_cv_stop();

// 8. 等待回调 CV_CB_EVENT_OCR_RESULT

// 9. 清理
acomp_cv_remove_callback(cv_event_handler);
acomp_cv_cleanup();
```

#### Pending FB 管理（零拷贝机制）

为了避免内存拷贝，摄像头 FB 直接传递给 AP 侧，需要管理 pending FB 队列：

```c
#define MAX_PENDING_FBS  3

typedef struct {
    lisa_camera_fb_t *fb;
    uint32_t addr;
} pending_fb_t;

static pending_fb_t s_pending_fbs[MAX_PENDING_FBS];

// 发送帧后保存 FB
static void pending_fb_push(lisa_camera_fb_t *fb) {
    taskENTER_CRITICAL();
    for (int i = 0; i < MAX_PENDING_FBS; i++) {
        if (s_pending_fbs[i].fb == NULL) {
            s_pending_fbs[i].fb = fb;
            s_pending_fbs[i].addr = (uint32_t)(uintptr_t)fb->buf;
            taskEXIT_CRITICAL();
            return;
        }
    }
    taskEXIT_CRITICAL();
    // 队列满，强制释放
    lisa_camera_release_fb(camera_dev, fb);
}

// AP 处理完成后释放 FB
static void pending_fb_release(uint32_t addr) {
    lisa_camera_fb_t *fb_to_release = NULL;
    taskENTER_CRITICAL();
    for (int i = 0; i < MAX_PENDING_FBS; i++) {
        if (s_pending_fbs[i].addr == addr && s_pending_fbs[i].fb != NULL) {
            fb_to_release = s_pending_fbs[i].fb;
            s_pending_fbs[i].fb = NULL;
            s_pending_fbs[i].addr = 0;
            break;
        }
    }
    taskEXIT_CRITICAL();
    if (fb_to_release) {
        lisa_camera_release_fb(camera_dev, fb_to_release);
    }
}

// 停止时释放所有 pending FB
static void pending_fb_release_all(void) {
    lisa_camera_fb_t *fbs[MAX_PENDING_FBS] = {NULL};
    taskENTER_CRITICAL();
    for (int i = 0; i < MAX_PENDING_FBS; i++) {
        fbs[i] = s_pending_fbs[i].fb;
        s_pending_fbs[i].fb = NULL;
        s_pending_fbs[i].addr = 0;
    }
    taskEXIT_CRITICAL();
    for (int i = 0; i < MAX_PENDING_FBS; i++) {
        if (fbs[i] != NULL) {
            lisa_camera_release_fb(camera_dev, fbs[i]);
        }
    }
}

// CV 回调中处理 FRAME_DONE 事件
static void cv_event_handler(uint32_t event, void *event_data, uint32_t event_data_len, void *priv) {
    if (event & CV_CB_EVENT_FRAME_DONE) {
        if (event_data && event_data_len >= sizeof(uint32_t)) {
            uint32_t fb_addr = *(uint32_t *)event_data;
            pending_fb_release(fb_addr);
        }
    }
    if (event & CV_CB_EVENT_OCR_RESULT) {
        // 处理 OCR 结果
        memcpy(ocr_result, event_data, event_data_len);
        xSemaphoreGive(cv_done_sem);
    }
}
```

#### 关键点

1. **摄像头初始化**：使用 SPI 总线，灰度图像格式，96x240 分辨率
2. **零拷贝传输**：只传递帧头（20 字节），包含 FB 地址，AP 侧直接访问 CP 侧内存
3. **Pending FB 管理**：发送后保存 FB，等待 `CV_CB_EVENT_FRAME_DONE` 后释放
4. **帧状态**：BEGIN (0) → CONTINUE (1) → END (2)
5. **资源加载**：Cutline 优先 Flash XIP，OCR 从 eMMC 加载
6. **停止流程**：先停摄像头，再发 END 帧，最后释放所有 pending FB

### TTS (acomp_xtts)

参考：`arcs-sdk/samples/algorithms/xtts`

```c
// 初始化
acomp_xtts_do_prepare(xtts_event_handler, NULL);
acomp_xtts_set_speed(50);
acomp_xtts_set_volume(50);
acomp_xtts_set_role(0);

// 合成
acomp_xtts_synth_text(text, strlen(text));

// 等待回调 XTTS_CB_EVENT_STATUS (PCM_END)
// PCM 数据通过 XTTS_CB_EVENT_STREAM_UPDATE 回调（暂时为空）

// 清理
acomp_xtts_do_cleanup();
```

### Translation (acomp_translation)

参考：`arcs-sdk/samples/algorithms/translation`

```c
// 初始化
acomp_translation_do_prepare(translation_event_handler, NULL);

// 翻译
acomp_translation_set_res_type(TRANS_TYPE_CN2EN); // 或 TRANS_TYPE_EN2CN
acomp_translation_translate(text, strlen(text));

// 等待回调 TRANS_CB_EVENT_RESULT

// 清理
acomp_translation_do_cleanup();
```

## 文件结构

```
src/server/scan_server/
├── scan_server.h          # 公共接口
├── scan_server.c          # 主逻辑 + 状态机
├── scan_cv.c              # CV 算法封装
├── scan_xtts.c            # XTTS 算法封装
├── scan_translation.c     # Translation 算法封装
└── CMakeLists.txt         # 构建配置
```

## 配置项

在应用的 `prj.conf` 中需要启用：

```ini
# scan_server 依赖
CONFIG_SCAN_SERVER=y

# 算法组件
CONFIG_ACOMP_CV=y
CONFIG_ACOMP_XTTS=y
CONFIG_ACOMP_TRANSLATION=y

# 摄像头
CONFIG_VIDEO_CAMERA=y

# 资源管理
CONFIG_ACOMP_RESMGR=y
CONFIG_DISK_MEM=y
CONFIG_DISK_MEM_SERVER=y
```

## 错误处理

### 错误码定义

```c
typedef enum {
    SCAN_ERROR_NONE = 0,
    SCAN_ERROR_CAMERA_FAILED = -1,      // 摄像头采集失败
    SCAN_ERROR_CV_INIT_FAILED = -2,     // CV 初始化失败
    SCAN_ERROR_OCR_FAILED = -3,         // OCR 识别失败
    SCAN_ERROR_XTTS_INIT_FAILED = -4,   // XTTS 初始化失败
    SCAN_ERROR_TTS_FAILED = -5,         // TTS 合成失败
    SCAN_ERROR_TRANS_INIT_FAILED = -6,  // Translation 初始化失败
    SCAN_ERROR_TRANSLATION_FAILED = -7, // 翻译失败
    SCAN_ERROR_ABORTED = -8,            // 用户中断
    SCAN_ERROR_TIMEOUT = -9,            // 超时
} scan_error_t;
```

### 错误处理策略

1. 算法初始化失败：发送 `PDK_MSG_SCAN_ERROR`，跳转到 IDLE
2. 算法执行超时：发送 `PDK_MSG_SCAN_ERROR`，清理资源，跳转到 IDLE
3. 用户中断：立即清理当前算法，发送 `PDK_MSG_SCAN_ERROR` (ABORTED)，跳转到 IDLE

## 资源管理

### 内存分配

- 图像缓冲区：从 PSRAM 分配（约 96x240 = 23KB）
- OCR/翻译结果：栈上分配（512 字节）
- 算法资源：由 acomp 框架管理（Flash/eMMC）

### 任务优先级

```c
#define SCAN_SERVER_TASK_PRIORITY    (configMAX_PRIORITIES / 2)
#define SCAN_SERVER_TASK_STACK_SIZE  (8 * 1024)
```

### 超时配置

```c
#define SCAN_CAMERA_TIMEOUT_MS       5000   // 摄像头采集超时
#define SCAN_OCR_TIMEOUT_MS          30000  // OCR 超时
#define SCAN_TTS_TIMEOUT_MS          60000  // TTS 超时
#define SCAN_TRANSLATION_TIMEOUT_MS  10000  // 翻译超时
```

## 测试计划

### 单元测试

1. 状态机转换测试
2. 中断处理测试
3. 错误恢复测试

### 集成测试

1. 完整扫描流程测试（OCR → TTS → Translation → TTS）
2. 中断后重启测试
3. 多次连续扫描测试
4. 算法资源清理验证

### 性能测试

1. 单次扫描耗时统计
2. 内存占用峰值测试
3. 算法资源加载时间测试

## 后续扩展

### Phase 1（当前）
- 实现基础状态机框架
- 集成 OCR、TTS、Translation 算法
- 消息通知机制
- 中断处理

### Phase 2（后续）
- TTS PCM 数据对接播放器
- 支持多语言翻译方向配置
- 优化算法资源预加载
- 添加扫描历史记录

### Phase 3（未来）
- 支持连续扫描模式
- 离线 OCR/翻译支持
- 云端识别备份方案

## 依赖关系

### 外部依赖

- `arcs-sdk`: acomp_cv, acomp_xtts, acomp_translation
- `src/framework`: pdk_msg
- `src/category/comm`: app_datas
- `src/middleware/video`: video_camera

### 被依赖

- 应用层通过 PDK 消息控制 scan_server
- 应用层通过 app_datas 读取扫描结果

## 注意事项

1. **算法单线程保证**：所有算法调用在同一任务中顺序执行，使用完毕立即 cleanup
2. **资源清理**：每个算法步骤完成后必须调用对应的 cleanup 函数
3. **中断安全**：中断处理必须等待当前算法步骤完成，不能强制终止
4. **超时保护**：所有算法调用都设置超时，避免死锁
5. **TTS 播放预留**：当前 TTS PCM 回调为空，后续需要对接播放器
6. **翻译方向**：当前默认中译英，后续可通过消息参数配置
