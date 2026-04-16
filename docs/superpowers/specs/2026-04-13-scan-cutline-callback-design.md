# Scan Server Cutline Callback Design

## Overview

将扫描服务的“点读模式”设计收敛为一个更直接的接口：`scan_server` 对外不再暴露 `SCAN_MODE_POINT_READ` 和 `scan_server_set_mode()`，只保留 `scan_server_set_cutline_cb(scan_cutline_image_cb_t cb, void *user_data)`。当应用层注册切行图片回调时，扫描流程在切行图片回传后直接结束，不再继续 OCR、TTS 和翻译；当回调注销后，恢复原有完整扫描流程。

## Motivation

现有实现把“是否回传切行图片”和“是否跳过 OCR/TTS/翻译”包装成一个显式工作模式，但系统内部真正依赖的只有“当前是否注册 cutline callback”。继续保留模式枚举会带来两套状态表达：

- `scan_server.mode`
- `scan_server.cutline_cb`

这两者一旦不同步，就会产生行为歧义。将设计收敛为“callback 是否存在”这一单一状态源，可以减少接口复杂度，也更符合当前扫描笔点读场景的真实需求。

## API Design

### Public API

```c
/**
 * @brief 注册/注销切行图片回调
 *
 * 注册后，扫描完成时会通过回调返回切行图片，并跳过 OCR/TTS/翻译流程。
 * 传入 NULL 注销回调，恢复正常扫描流程。
 *
 * @param cb         切行图片回调，NULL 表示注销
 * @param user_data  传递给回调的用户数据
 */
void scan_server_set_cutline_cb(scan_cutline_image_cb_t cb, void *user_data);
```

### Removed API

以下接口和类型从 `scan_server` 公共头文件中移除：

```c
typedef enum {
    SCAN_MODE_SCAN = 0,
    SCAN_MODE_POINT_READ,
} scan_mode_e;

int scan_server_set_mode(scan_mode_e mode, scan_cutline_image_cb_t cb, void *user_data);
```

## Behavior

### Default Scan Flow

未注册 cutline callback 时，流程保持不变：

```
按键按下 → 拍摄帧 → 切行 → OCR → 语言检测 → 原文TTS → 翻译 → 译文TTS → DONE
```

### Cutline Callback Flow

注册 cutline callback 后，流程改为：

```
按键按下 → 拍摄帧 → 切行 → 逐行调用 cb(image_data, w, h, user_data) → DONE
```

行为约束如下：

- 每切出一行图片，`scan_cv` 立即调用一次回调
- `scan_server` 在 `OCR_DONE` 阶段检查 `cutline_cb` 是否已注册
- 若已注册，则直接清理 `scan_cv` 资源并进入 `DONE`
- 不进入 OCR 结果处理
- 不进入 TTS 合成
- 不进入翻译流程
- 仍然保留扫描完成通知与现有状态机收尾逻辑

## Implementation

### Files to Modify

1. `src/server/scan_server/scan_server.h`
   - 删除 `scan_mode_e`
   - 删除 `scan_server_set_mode()` 声明
   - 保留并使用 `scan_server_set_cutline_cb()` 声明

2. `src/server/scan_server/scan_server.c`
   - 删除 `g_scan_server.mode`
   - 保留 `cutline_cb` 和 `cutline_cb_user_data`
   - 新增 `scan_server_set_cutline_cb()` 实现
   - 在 `handle_state_ocr_done()` 中改为使用 `g_scan_server.cutline_cb != NULL` 判断是否跳过 OCR/TTS/翻译

3. `src/shell/cmd/scan.c`
   - `scan_cutline_enable` 命令用于注册 cutline callback
   - `scan_cutline_disable` 命令用于注销 cutline callback
   - 日志文案从“set mode/restore mode”调整为“enable/disable cutline callback”

### State Machine Change

原有状态判断依赖显式模式：

```
SCANNING → OCR_DONE → TTS_ORIGINAL → ... → DONE
```

调整后不再有“模式”分支，只有“是否存在 callback”分支：

```
SCANNING → OCR_DONE
  ├─ cutline_cb == NULL   → TTS_ORIGINAL → ... → DONE
  └─ cutline_cb != NULL   → cleanup → DONE
```

## Error Handling

- `scan_server_set_cutline_cb()` 为普通 setter，不返回错误码
- 传入 `NULL` 视为合法注销操作
- `scan_cv_set_cutline_cb()` 与 `scan_server` 内部保存的 callback 必须同时更新，避免行为不一致
- 若应用层在扫描过程中切换 callback，沿用当前已有约定：下一次扫描生效，不额外引入中途切换保护

## Validation

实现完成后至少验证以下内容：

1. 代码库中不再存在 `SCAN_MODE_POINT_READ`、`scan_mode_e`、`scan_server_set_mode()` 的生产代码引用
2. `scan_server.h`、`scan_server.c`、`scan.c` 的接口声明和调用保持一致
3. 注册 callback 后，扫描流程在 cutline 回调后直接结束，不再进入 OCR/TTS/翻译分支
4. 注销 callback 后，恢复原有完整扫描流程
