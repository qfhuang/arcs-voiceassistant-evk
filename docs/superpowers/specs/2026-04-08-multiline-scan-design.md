# 多行扫描及打断功能设计

## 概述

在 scan_server 现有单行扫描流程基础上，新增多行扫描模式和打断机制。多行模式下，OCR 完成后延时等待下一次扫描，超时后再执行 TTS 和翻译。在 TTS/翻译执行过程中，如果收到新的扫描开始信号，则打断当前流程，进入新的扫描流程。

## 背景

当前 scan_server 只支持单行扫描：扫描一行 → OCR → TTS → 翻译 → TTS。用户需要扫描多行文本时，每行都会独立走完整流程，无法将多行文本合并后统一处理。

## 需求

1. **多行扫描**：OCR 完成后，延时等待下一次扫描。如果在超时前收到新的 `PDK_MSG_SCAN_START`，则继续扫描下一行并拼接 OCR 结果。超时后将拼接的完整文本送入 TTS 和翻译流程。
2. **打断机制**：在 OCR、TTS 或翻译过程中，收到新的 `PDK_MSG_SCAN_START` 时，中断当前流程，进入新的扫描流程。打断时需调用 `acomp_xtts_stop()` / `acomp_translation_stop()` 通知 AP 侧算法停止，等待回调返回后再执行资源清理，保证算法不会并行处理。
3. **配置接口**：提供 API 供应用层配置多行超时时间，默认 1000ms。

## 状态机变更

### 新增状态

在 `SCAN_STATE_OCR_DONE` 和 `SCAN_STATE_TTS_ORIGINAL` 之间插入 `SCAN_STATE_MULTILINE_WAITING`。

### 状态转换

单行模式（`tool_scan_mode_value == SCAN_CALIB_MODE_SINGLELINE`）：
- `OCR_DONE` 直接跳到 `TTS_ORIGINAL`，行为不变。

多行模式（`tool_scan_mode_value == SCAN_CALIB_MODE_MULTILINE`）：

```
IDLE
  ↓ (SCAN_START)
SCANNING → 逐帧采集
  ↓ (SCAN_STOP)
OCR_DONE
  - 拼接 OCR 结果到 app_datas.scan_ocr_text（直接追加，无分隔符）
  ↓
MULTILINE_WAITING
  - xSemaphoreTake(state_sem, multiline_timeout_ms)
  ↓ (收到新 SCAN_START)        ↓ (超时)
SCANNING（下一行）            发送 PDK_MSG_SCAN_OCR_RESULT
                              ↓
                            TTS_ORIGINAL → ... → DONE → IDLE
```

### g_scan_server 新增字段

```c
uint32_t multiline_timeout_ms;  // 多行等待超时，默认 1000ms
```

多行文本拼接直接使用 `app_datas.scan_ocr_text` 作为缓冲区，不额外分配内存。

## 打断机制

### 触发条件

在 TTS 或翻译阶段（`TTS_ORIGINAL`、`TTS_ORIGINAL_PLAYING`、`TRANSLATING`、`TRANSLATION_DONE`、`TTS_TRANSLATED`、`TTS_TRANSLATED_PLAYING`），收到新的 `PDK_MSG_SCAN_START`。

### on_scan_start 回调中的打断逻辑

```c
on_scan_start() {
    if (状态是 TTS_ORIGINAL / TTS_ORIGINAL_PLAYING) {
        acomp_xtts_stop();
        abort_flag = true;
        return;  // 不给 state_sem，等阻塞函数自行返回
    }
    if (状态是 TRANSLATING) {
        acomp_translation_stop();
        abort_flag = true;
        return;
    }
    if (状态是 TRANSLATION_DONE / TTS_TRANSLATED / TTS_TRANSLATED_PLAYING) {
        acomp_xtts_stop();
        abort_flag = true;
        return;
    }
    if (状态是 MULTILINE_WAITING) {
        // 正常多行继续，不是打断
        state = SCANNING;
        scan_led_set(true);
        xSemaphoreGive(state_sem);  // 唤醒超时等待
        return;
    }
    // 其他状态走正常流程
}
```

### 打断执行流程

以 TTS 阶段被打断为例：

1. `on_scan_start` 回调中调用 `acomp_xtts_stop()`，设置 `abort_flag = true`
2. 不给 `state_sem`——等阻塞函数通过回调自行返回
3. AP 侧算法停止，触发 `XTTS_STATUS_PCM_STOP` 回调
4. 回调中设置 `xtts_finished = true`，释放 `xtts_done_sem`
5. `scan_xtts_synthesize()` 中阻塞的 `xSemaphoreTake` 返回
6. 状态机 handle 函数检查 `abort_flag`，执行以下步骤：
   a. `scan_xtts_cleanup()` 清理算法资源
   b. 清空 `app_datas.scan_ocr_text`（新扫描是全新流程）
   c. 点亮扫描 LED
   d. 设置 `state = SCAN_STATE_SCANNING`
   e. 给 `state_sem` 驱动状态机进入新扫描

翻译阶段被打断同理，调用 `acomp_translation_stop()` 后等待回调返回。

注意：`scan_cv_cleanup()` 只重置 per-scan 状态，不销毁摄像头/CV 基础设施，因此打断后重新进入 `SCANNING` 无需重新 `scan_cv_init()`。

### 关键约束

- `acomp_xtts_stop()` / `acomp_translation_stop()` 在消息回调中调用（非阻塞）
- `do_cleanup()` 在状态机任务中调用（等算法回调完成后）
- 保证算法不会并行处理：先 stop → 等回调 → cleanup → 再启动新算法

## 公共 API

### 新增接口

```c
/**
 * @brief 设置多行扫描超时时间
 * @param timeout_ms 超时时间（毫秒），0 表示禁用多行等待
 */
void scan_server_set_multiline_timeout(uint32_t timeout_ms);
```

### 模式切换

复用现有 USB 校准工具的 `SCAN_CALIB_CMD_SET_MODE` 命令。`SCAN_CALIB_MODE_MULTILINE` 启用多行模式，`SCAN_CALIB_MODE_SINGLELINE` 恢复单行模式。无需新增命令。

### 消息

不新增 PDK 消息。多行等待超时后复用 `PDK_MSG_SCAN_OCR_RESULT` 发送拼接后的完整文本。

## 文件改动范围

| 文件 | 改动 |
|------|------|
| `scan_server.h` | 新增 `scan_server_set_multiline_timeout()` |
| `scan_server.c` | 新增 `SCAN_STATE_MULTILINE_WAITING` 状态；`on_scan_start` 中增加打断逻辑（调用 stop API）；`handle_state_ocr_done` 中增加多行拼接和模式判断；新增 `handle_state_multiline_waiting`；各 handle 函数中 abort 后跳转到 `SCANNING` 而非 `DONE` |
| `scan_xtts.c` | 无需改动（stop 后 PCM_STOP 回调已能正确释放信号量） |
| `scan_translation.c` | 无需改动（stop 后回调已能正确释放信号量） |
