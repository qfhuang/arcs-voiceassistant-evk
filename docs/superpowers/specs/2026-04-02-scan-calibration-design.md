# 扫描笔校准模式设计

## 概述

为 `src/server/scan_server` 增加扫描笔校准模式，使设备能够直接兼容现有 `tools/scan_adjust_tool/scan_adjust.py`，在不修改 PC 端工具协议的前提下完成以下能力：

- 进入校准模式后，通过 USB CDC 接收校准命令
- 在本地 `START/STOP` 控制下持续从摄像头取原始灰度图并发送给 PC
- 通过 `lisa_camera_set_crop()` 立即应用 X/Y 裁剪参数
- 保留亮度、左右手和保存参数接口，但本期不下发真实寄存器，也不做持久化

本设计将 `scan_server` 从单一的 OCR 工作流状态机扩展为“正常扫描模式 + 校准模式”的统一编排器，同时把校准协议接入现有 USB CDC 接收链路，避免多个模块并发读取同一个 CDC 端口。

## 背景与约束

- 当前 `scan_server` 已实现正常扫描流程：`OCR -> TTS -> translation -> TTS`
- 现有校准工具协议固定，不能修改 `tools/scan_adjust_tool/scan_adjust.py`
- 校准模式与 OCR 算法无关，不启动 `scan_cv`、`acomp_cv`、TTS 或 translation
- 校准模式下，PC 端 `SET_MODE(0x06)` 仅表示进入校准模式，不自动开始出图
- 校准模式下，设备侧本地 `PDK_MSG_SCAN_START/STOP/ABORT` 和扫描按键仍然有效，但语义切换为“开始/停止连续出图”
- 如果设备正在执行正常扫描流程时收到 `SET_MODE(0x06)`，必须等待当前流程自然结束后再进入校准模式
- `SET_MODE(0x00)` 和 `SET_MODE(0x01)` 都表示退出校准模式，但仍需记住其 singleline/multiline 值，供后续扩展使用
- `SAVE_PARAMS(0xA6)` 本期不做真实持久化，但必须返回成功响应 `0xC2 0x00`

## 目标

1. 在不改变 PC 端工具协议和界面的前提下，让设备兼容 `0xA1~0xA7` 命令和 `IMGC + SIZE + BMP` 图像输出格式
2. 将校准模式纳入 `scan_server` 统一编排，避免与正常扫描流程争用相机资源
3. 在校准模式下仅做“取图 + 参数控制”，不触发 OCR/TTS/translation
4. 让 `SET_COORD` 和 `ADJUST_COORD` 在连续出图时立即生效
5. 保证正常扫描流程不回归，未进入校准模式时行为与当前实现一致

## 非目标

- 本期不实现亮度到真实相机寄存器的映射
- 本期不实现左右手到真实相机寄存器或图像方向配置的映射
- 本期不将校准参数保存到 KV/NVS，也不在启动时恢复
- 本期不扩展新的 USB 命令，不修改工具协议
- 本期不在校准模式下输出 OCR 结果或任何正常扫描业务消息

## 方案选择

最终采用“方案 1：在 `scan_server` 中做双模式编排，并将校准协议接入现有 USB CDC 接收链路”。

选择原因：

- 符合“适配当前 `src/server/scan_server`”的目标
- 可以复用现有本地 `START/STOP/ABORT` 和扫描按键入口
- 相机资源可以由 `scan_server` 统一仲裁，避免校准逻辑和正常扫描逻辑并发访问相机
- 避免在 TinyUSB CDC 上出现多个接收方并发读取的问题

## 整体架构

### 组件划分

- `scan_server`
  - 统一编排正常扫描模式和校准模式
  - 统一接收本地 `PDK_MSG_SCAN_START/STOP/ABORT`
  - 统一仲裁相机占用
- `scan_cv`
  - 只服务正常扫描模式
  - 保持现有 OCR 相关职责不变
- 新增 `scan_calib`
  - 处理校准协议命令
  - 维护校准参数缓存
  - 管理校准模式下的连续取图
  - 构造 BMP 并通过 USB CDC 发送
- `app_usb_cdc`
  - 继续作为唯一 CDC 接收入口
  - 在现有音频协议之外新增校准协议分流
  - 提供裸字节发送能力给校准模块

### 架构关系

```text
PC: scan_adjust.py
    |
USB CDC
    |
app_usb_cdc RX task
    |-- 现有音频 CDC 协议
    `-- 校准协议 0xA1~0xA7 -> scan_calib / scan_server

本地 START/STOP/ABORT / 扫描按键
    |
scan_server
    |-- 正常模式 -> scan_cv -> OCR/TTS/translation
    `-- 校准模式 -> scan_calib -> camera -> BMP -> USB CDC
```

## 状态模型

### 模式层

```c
typedef enum {
    SCAN_RUNTIME_NORMAL = 0,
    SCAN_RUNTIME_CALIBRATION,
} scan_runtime_mode_t;
```

### 正常模式运行态

沿用当前状态机：

- `SCAN_STATE_IDLE`
- `SCAN_STATE_SCANNING`
- `SCAN_STATE_OCR_DONE`
- `SCAN_STATE_TTS_ORIGINAL`
- `SCAN_STATE_TTS_ORIGINAL_PLAYING`
- `SCAN_STATE_TRANSLATING`
- `SCAN_STATE_TRANSLATION_DONE`
- `SCAN_STATE_TTS_TRANSLATED`
- `SCAN_STATE_TTS_TRANSLATED_PLAYING`
- `SCAN_STATE_DONE`
- `SCAN_STATE_ERROR`

### 校准模式运行态

新增校准子状态：

```c
typedef enum {
    SCAN_CALIB_IDLE = 0,
    SCAN_CALIB_STREAMING,
    SCAN_CALIB_ERROR,
} scan_calib_state_t;
```

### 模式切换规则

- 收到 `SET_MODE(0x06)`
  - 如果当前为正常模式且处于 `IDLE`，立即切到 `SCAN_RUNTIME_CALIBRATION + SCAN_CALIB_IDLE`
  - 如果当前正在执行正常扫描流程，设置 `pending_enter_calibration = true`，等正常流程进入 `DONE/IDLE` 后再切换
- 收到 `SET_MODE(0x00)` 或 `SET_MODE(0x01)`
  - 如果当前已在校准模式：
    - 若正在 `SCAN_CALIB_STREAMING`，先停止出图
    - 切回正常模式 `SCAN_STATE_IDLE`
  - 如果当前只是挂起了待进入校准模式请求，则取消该挂起请求
  - 记录最新工具模式值 `0` 或 `1`，本期不改变正常扫描行为

### 挂起进入校准期间的命令处理

现有 `scan_adjust.py` 在发送 `SET_MODE(0x06)` 后会立即继续发送 `GET_BRIGHTNESS` 和 `GET_COORD`。因此当 `pending_enter_calibration = true` 时，设备不能简单丢弃后续校准命令。

挂起期间的处理规则：

- `GET_BRIGHTNESS`
  - 立即返回当前缓存亮度值
- `GET_COORD`
  - 立即返回当前缓存坐标值
- `SET_BRIGHTNESS`
  - 立即更新缓存值
  - 不触碰当前正常扫描流程的硬件状态
- `SET_COORD` / `ADJUST_COORD`
  - 只更新缓存参数
  - 不在当前正常扫描流程中调用 `lisa_camera_set_crop()`
  - 等真正切入校准模式后再应用到硬件
- `SAVE_PARAMS`
  - 立即返回成功，占位行为与校准模式内一致

这样既能保证工具进入调试模式时拿到预期响应，又不会在正常扫描尚未结束时打断或扰动当前 OCR 工作流。

### 校准模式下的本地控制语义

- `PDK_MSG_SCAN_START`
  - `SCAN_CALIB_IDLE -> SCAN_CALIB_STREAMING`
- `PDK_MSG_SCAN_STOP`
  - `SCAN_CALIB_STREAMING -> SCAN_CALIB_IDLE`
- `PDK_MSG_SCAN_ABORT`
  - `SCAN_CALIB_STREAMING -> SCAN_CALIB_IDLE`
  - `SCAN_CALIB_IDLE` 保持不变

### 校准模式消息约束

校准模式下禁止发布以下正常扫描业务消息：

- `PDK_MSG_SCAN_OCR_RESULT`
- `PDK_MSG_SCAN_TTS_ORIGINAL_START`
- `PDK_MSG_SCAN_TTS_ORIGINAL_DONE`
- `PDK_MSG_SCAN_TRANSLATION_RESULT`
- `PDK_MSG_SCAN_TTS_TRANSLATED_START`
- `PDK_MSG_SCAN_TTS_TRANSLATED_DONE`
- `PDK_MSG_SCAN_COMPLETED`

校准模式只负责本地日志和 USB 工具交互，不产生 OCR/TTS/translation 业务事件。

## USB 协议接入设计

### 单接收入口原则

设备侧 TinyUSB CDC 只能保留一个接收入口。当前 `app_usb_cdc` 已有一个 CDC RX 任务用于解析音频协议，因此校准协议必须接入该任务，而不能让 `scan_server` 或 `scan_calib` 直接调用 `tud_cdc_n_read()`。

### 协议分流策略

在 `app_usb_cdc.c` 的现有 CDC RX 任务中增加协议分流：

- 如果字节流匹配现有音频协议帧头 `0xAA 0x55`，继续走 `cdc_protocol` 解析逻辑
- 如果首字节属于校准工具命令集合 `0xA1~0xA7`，按固定命令长度解析后转发给校准处理入口

固定命令长度：

- `0xA1` -> 2 bytes
- `0xA2` -> 2 bytes
- `0xA3` -> 2 bytes
- `0xA4` -> 1 byte
- `0xA5` -> 5 bytes
- `0xA6` -> 1 byte
- `0xA7` -> 1 byte

### 命令转发接口

建议新增以下接口之一：

```c
int scan_server_handle_calib_usb_cmd(const uint8_t *buf, uint32_t len);
```

或更清晰地放到校准子模块中：

```c
int scan_calib_handle_usb_cmd(const uint8_t *buf, uint32_t len);
```

由 `scan_server` 再决定是否立即处理或切换模式。

### CDC 发送接口

为避免 `scan_calib` 直接依赖 TinyUSB 细节，建议由 `app_usb_cdc` 暴露一个裸字节发送接口：

```c
int app_usb_cdc_send_raw(const uint8_t *data, uint32_t len);
```

该接口用于发送：

- `0xC1` 坐标响应
- `0xC2` 保存结果响应
- `0xC3` 亮度响应
- `IMGC + SIZE + BMP` 图像包

## 校准协议语义

### `0xA1 SET_MODE`

- `0x06`
  - 请求进入校准模式
  - 不自动开始出图
- `0x00`
  - 退出校准模式
  - 记录工具模式值为 singleline
- `0x01`
  - 退出校准模式
  - 记录工具模式值为 multiline

### `0xA2 SET_BRIGHTNESS`

- 更新 `brightness` 缓存值
- 本期不写相机寄存器
- 若当前处于 `pending_enter_calibration = true`，仍然只更新缓存值
- 无直接响应

### `0xA3 ADJUST_COORD`

- 按方向步进调整 `coord_x/coord_y`
- 如果当前已在校准模式，立即调用 `lisa_camera_set_crop()`
- 如果当前只是挂起进入校准模式，则只更新缓存，待真正进入校准模式后再应用
- 成功后立即返回 `0xC1`

### `0xA4 GET_COORD`

- 返回当前缓存坐标：

```text
0xC1 + X_LOW + X_HIGH + Y_LOW + Y_HIGH
```

### `0xA5 SET_COORD`

- 设置绝对 `coord_x/coord_y`
- 如果当前已在校准模式，立即调用 `lisa_camera_set_crop()`
- 如果当前只是挂起进入校准模式，则只更新缓存，待真正进入校准模式后再应用
- 保持与现有工具约定一致，无直接响应

### `0xA6 SAVE_PARAMS`

- 本期不持久化
- 固定返回成功：

```text
0xC2 0x00
```

### `0xA7 GET_BRIGHTNESS`

- 返回当前缓存亮度值：

```text
0xC3 VALUE
```

## 校准参数模型

建议在 `scan_calib` 中维护独立上下文：

```c
typedef struct {
    int16_t coord_x;
    int16_t coord_y;
    uint8_t brightness;
    uint8_t tool_scan_mode_value;   /* 0 or 1, reserved for future use */
    bool calibration_mode;
    bool streaming;
    uint8_t error_code;
} scan_calib_ctx_t;
```

参数语义：

- `coord_x/coord_y`
  - 通过 `lisa_camera_set_crop()` 映射到摄像头裁剪/取图位置
- `brightness`
  - 仅为工具侧可读写的抽象占位值
- `tool_scan_mode_value`
  - 记住 singleline/multiline 取值，当前不改变行为

## 校准取图与图像输出

### 取图链路

校准模式不复用 `scan_cv`，直接通过 `lisa_camera_*` API 读取原始灰度帧。

`SCAN_CALIB_STREAMING` 中的处理流程：

1. 确保相机已启动
2. 循环调用 `lisa_camera_capture()`
3. 首帧丢弃，避免不稳定图像影响调试
4. 将后续帧转换为 BMP
5. 通过 USB CDC 发送 `IMGC + SIZE + BMP`
6. 释放当前 frame buffer

### 图像格式

保持与现有工具兼容：

- 颜色深度：8-bit grayscale
- 数据格式：完整 BMP 文件
- 包格式：

```text
IMGC(4 bytes) + SIZE(4 bytes LE) + BMP DATA
```

- 初始分辨率沿用当前相机设置 `96x240`

### BMP 封包要求

- 包含标准 BMP header
- 包含 256 色灰度调色板
- 行数据按 BMP 规则 4 字节对齐
- 尽量复用缓冲区，避免每帧大块动态分配

## 裁剪参数应用

### 即时生效

`SET_COORD` 和 `ADJUST_COORD` 在校准模式下必须立即生效，不要求先 `STOP` 再 `START`。

实现要求：

- 命令处理线程更新 `coord_x/coord_y`
- 立即构造 `lisa_camera_crop_t`
- 直接调用 `lisa_camera_set_crop()`

### 失败处理

如果 `lisa_camera_set_crop()` 返回失败：

- 保留旧参数
- 记录日志
- 对 `ADJUST_COORD` 仍返回旧值坐标响应
- 不切换到正常模式

## 相机资源仲裁

### 统一仲裁原则

相机只能被一个模式占用，仲裁逻辑必须由 `scan_server` 统一管理。

### 正常模式

- 只有正常扫描流程可以调用 `scan_cv_*`
- 退出正常模式前，必须完整释放 OCR 流程中的相机和相关资源

### 校准模式

- 只有 `scan_calib` 可以直接取帧
- 进入校准模式前必须确认正常扫描已结束

### 挂起切换

当正常扫描进行中收到 `SET_MODE(0x06)`：

- 设置 `pending_enter_calibration = true`
- 当前扫描继续自然完成
- 在 `SCAN_STATE_DONE` 或回到 `SCAN_STATE_IDLE` 后切入 `SCAN_CALIB_IDLE`

如果在挂起期间又收到 `SET_MODE(0x00/0x01)`：

- 清除 `pending_enter_calibration`
- 保持正常模式

## 错误处理

### 校准模式错误分类

建议至少区分：

- 相机启动失败
- 取帧失败
- BMP 封包失败
- USB 发送失败
- 裁剪参数应用失败

### 状态处理策略

- 单次取帧失败或单次发送失败：
  - 记录日志
  - 继续下一轮
- 连续失败达到阈值：
  - 进入 `SCAN_CALIB_ERROR`

### `SCAN_CALIB_ERROR` 恢复策略

- 收到本地 `START`：允许重新尝试进入 `SCAN_CALIB_STREAMING`
- 收到 `SET_MODE(0x00/0x01)`：退出校准模式回正常 `IDLE`
- 参数查询类命令仍可继续响应

## 文件改动范围

### 修改

- `src/server/scan_server/scan_server.c`
  - 扩展为双模式编排
- `src/server/scan_server/scan_server.h`
  - 暴露校准命令入口或模式控制接口
- `src/server/scan_server/CMakeLists.txt`
  - 增加 `scan_calib.c`
- `src/middleware/usb/app_usb_cdc.c`
  - 增加校准协议分流和原始发送接口
- `src/middleware/usb/app_usb_cdc.h`
  - 暴露 `app_usb_cdc_send_raw()`

### 新增

- `src/server/scan_server/scan_calib.c`
- `src/server/scan_server/scan_calib.h`

### 本期不修改

- `src/category/comm/app_datas.h`
- `src/category/comm/app_datas.c`
- KV/NVS 持久化相关代码
- `tools/scan_adjust_tool/scan_adjust.py`

## 测试设计

### 协议兼容测试

使用现有 `tools/scan_adjust_tool/scan_adjust.py` 直接连接设备，验证：

- 能进入校准模式
- 能读取当前亮度
- 能读取当前坐标
- 能调整坐标
- 能设置绝对坐标
- `SAVE_PARAMS` 返回成功

### 模式切换测试

- 正常空闲时发送 `SET_MODE(0x06)`，进入 `SCAN_CALIB_IDLE`
- 正常扫描进行中发送 `SET_MODE(0x06)`，等待自然结束后进入 `SCAN_CALIB_IDLE`
- 在挂起期间发送 `SET_MODE(0x00/0x01)`，正确取消挂起
- 校准模式中发送 `SET_MODE(0x00/0x01)`，退出回正常 `IDLE`

### 本地控制测试

- 校准模式下本地 `START` 开始持续出图
- 校准模式下本地 `STOP` 停止持续出图
- 校准模式下本地 `ABORT` 停止持续出图并回 `CALIB_IDLE`

### 图像与参数联动测试

- 工具能稳定显示原始 BMP
- 连续出图过程中执行 `SET_COORD`
  - 图像位置立即变化
- 连续出图过程中执行 `ADJUST_COORD`
  - 图像位置立即变化

### 正常流程回归测试

- 未进入校准模式时，正常扫描流程保持当前行为
- OCR/TTS/translation 链路不受影响
- 现有音频 CDC 协议功能不回归

## 风险与缓解

### CDC 协议分流风险

风险：校准协议和音频 CDC 协议共用同一个 CDC 接收任务，误判会导致解析异常。

缓解：

- 校准协议只识别 `0xA1~0xA7` 的固定长度命令
- 音频协议优先按 `0xAA 0x55` 帧头解析
- 任何无法识别的数据直接丢弃并记录日志

### 相机资源竞争风险

风险：校准取图与正常扫描流程并发访问相机。

缓解：

- 只允许 `scan_server` 控制模式切换
- 正常流程未结束前，校准请求只能挂起
- 校准模式中禁止启动 `scan_cv`

### 内存与性能风险

风险：每帧构造 BMP 时频繁申请和释放大块内存。

缓解：

- 预分配并复用 BMP 缓冲区
- 只保留单帧工作缓冲
- 发送失败时优先丢帧，不阻塞后续命令处理

## 实施摘要

本设计将 `scan_server` 扩展为统一模式编排器，在不修改 PC 端工具协议的前提下，为扫描笔增加校准模式。校准模式与 OCR 算法解耦，只做原始相机取图和参数控制；正常扫描模式继续保留现有 OCR/TTS/translation 工作流。USB 侧通过现有 `app_usb_cdc` 接收任务完成协议分流，确保设备端只有一个 CDC 读入口，从而避免资源冲突。
