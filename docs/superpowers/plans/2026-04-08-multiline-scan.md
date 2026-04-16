# 多行扫描及打断功能 Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** 在 scan_server 中实现多行扫描模式（OCR 结果拼接 + 超时等待）和打断机制（TTS/翻译过程中收到新扫描时中断当前流程）。

**Architecture:** 在现有状态机中新增 `SCAN_STATE_MULTILINE_WAITING` 状态，OCR 完成后根据模式决定是否进入等待。打断通过在 `on_scan_start` 回调中调用 `acomp_xtts_stop()` / `acomp_translation_stop()` 实现，等待算法回调返回后由状态机任务完成 cleanup 和状态切换。

**Tech Stack:** C (FreeRTOS), acomp SDK (xtts/translation/cv), PDK 消息框架

**Spec:** `docs/superpowers/specs/2026-04-08-multiline-scan-design.md`

---

## File Structure

| 文件 | 职责 | 改动类型 |
|------|------|----------|
| `src/server/scan_server/scan_server.h` | 公共 API | 修改：新增 `scan_server_set_multiline_timeout()` |
| `src/server/scan_server/scan_server.c` | 状态机主逻辑 | 修改：新增状态、打断逻辑、多行拼接 |

`scan_xtts.c` 和 `scan_translation.c` 无需改动。

---

### Task 1: 新增状态枚举和 context 字段

**Files:**
- Modify: `src/server/scan_server/scan_server.c:36-48` (scan_state_t 枚举)
- Modify: `src/server/scan_server/scan_server.c:72-92` (g_scan_server 结构体)

- [ ] **Step 1: 在 scan_state_t 枚举中新增 SCAN_STATE_MULTILINE_WAITING**

在 `SCAN_STATE_OCR_DONE` 之后插入新状态：

```c
typedef enum {
    SCAN_STATE_IDLE = 0,
    SCAN_STATE_SCANNING,
    SCAN_STATE_OCR_DONE,
    SCAN_STATE_MULTILINE_WAITING,     /* 新增：多行模式等待下一次扫描 */
    SCAN_STATE_TTS_ORIGINAL,
    SCAN_STATE_TTS_ORIGINAL_PLAYING,
    SCAN_STATE_TRANSLATING,
    SCAN_STATE_TRANSLATION_DONE,
    SCAN_STATE_TTS_TRANSLATED,
    SCAN_STATE_TTS_TRANSLATED_PLAYING,
    SCAN_STATE_DONE,
    SCAN_STATE_ERROR
} scan_state_t;
```

- [ ] **Step 2: 在 g_scan_server 中新增 multiline_timeout_ms 字段**

在 `tool_scan_mode_value` 字段之后添加：

```c
static struct {
    scan_runtime_mode_t runtime_mode;
    scan_state_t state;
    scan_calib_state_t calib_state;
    scan_error_t error;
    bool abort_flag;
    bool stop_flag;
    bool pending_enter_calibration;
    uint8_t tool_scan_mode_value;
    uint32_t multiline_timeout_ms;    /* 新增：多行等待超时，默认 1000ms */
    SemaphoreHandle_t state_sem;
    TaskHandle_t task_handle;
} g_scan_server = {
    .runtime_mode = SCAN_RUNTIME_NORMAL,
    .state = SCAN_STATE_IDLE,
    .calib_state = SCAN_CALIB_IDLE,
    .error = SCAN_ERR_NONE,
    .abort_flag = false,
    .stop_flag = false,
    .pending_enter_calibration = false,
    .tool_scan_mode_value = SCAN_CALIB_MODE_SINGLELINE,
    .multiline_timeout_ms = 1000,     /* 新增：默认 1s */
};
```

- [ ] **Step 3: Commit**

```bash
git add src/server/scan_server/scan_server.c
git commit -m "feat(scanpen): add multiline waiting state and timeout field"
```

---

### Task 2: 新增公共 API scan_server_set_multiline_timeout

**Files:**
- Modify: `src/server/scan_server/scan_server.h`
- Modify: `src/server/scan_server/scan_server.c`

- [ ] **Step 1: 在 scan_server.h 中声明新 API**

在 `scan_server_init()` 声明之后添加：

```c
/**
 * @brief 设置多行扫描超时时间
 * @param timeout_ms 超时时间（毫秒），0 表示禁用多行等待
 */
void scan_server_set_multiline_timeout(uint32_t timeout_ms);
```

- [ ] **Step 2: 在 scan_server.c 末尾实现该函数**

在 `scan_server_init()` 函数之后添加：

```c
void scan_server_set_multiline_timeout(uint32_t timeout_ms)
{
    g_scan_server.multiline_timeout_ms = timeout_ms;
    LISA_LOGI(TAG, "multiline timeout set to %u ms", timeout_ms);
}
```

- [ ] **Step 3: Commit**

```bash
git add src/server/scan_server/scan_server.h src/server/scan_server/scan_server.c
git commit -m "feat(scanpen): add scan_server_set_multiline_timeout API"
```

---

### Task 3: 修改 handle_state_ocr_done 支持多行拼接

**Files:**
- Modify: `src/server/scan_server/scan_server.c` (handle_state_ocr_done 函数，约 388-421 行)

- [ ] **Step 1: 修改 handle_state_ocr_done 实现多行拼接逻辑**

替换整个 `handle_state_ocr_done` 函数：

```c
static void handle_state_ocr_done(void)
{
    LISA_LOGI(TAG, "OCR completed, retrieving result");

    const char *ocr_text = scan_cv_get_ocr_result();
    if (!ocr_text || strlen(ocr_text) == 0) {
        LISA_LOGE(TAG, "OCR result is empty");
        g_scan_server.error = SCAN_ERR_OCR_FAILED;
        g_scan_server.state = SCAN_STATE_ERROR;
        return;
    }

    struct app_datas *datas = get_app_datas();
    if (!datas) {
        g_scan_server.error = SCAN_ERR_OCR_FAILED;
        g_scan_server.state = SCAN_STATE_ERROR;
        return;
    }

    bool is_multiline = (g_scan_server.tool_scan_mode_value == SCAN_CALIB_MODE_MULTILINE);

    if (is_multiline) {
        /* 多行模式：追加拼接到 scan_ocr_text */
        size_t cur_len = strlen(datas->scan_ocr_text);
        size_t new_len = strlen(ocr_text);
        size_t buf_size = sizeof(datas->scan_ocr_text);

        if (cur_len + new_len < buf_size) {
            memcpy(datas->scan_ocr_text + cur_len, ocr_text, new_len);
            datas->scan_ocr_text[cur_len + new_len] = '\0';
        } else {
            /* 缓冲区不够，截断 */
            size_t copy_len = buf_size - 1 - cur_len;
            if (copy_len > 0) {
                memcpy(datas->scan_ocr_text + cur_len, ocr_text, copy_len);
            }
            datas->scan_ocr_text[buf_size - 1] = '\0';
            LISA_LOGW(TAG, "multiline buffer full, text truncated");
        }
        LISA_LOGI(TAG, "Multiline OCR text (appended): %s", datas->scan_ocr_text);
    } else {
        /* 单行模式：直接覆盖 */
        strncpy(datas->scan_ocr_text, ocr_text, sizeof(datas->scan_ocr_text) - 1);
        datas->scan_ocr_text[sizeof(datas->scan_ocr_text) - 1] = '\0';
        LISA_LOGI(TAG, "OCR text: %s", ocr_text);
    }

    /* Cleanup CV resources */
    scan_cv_cleanup();

    if (g_scan_server.abort_flag) {
        LISA_LOGI(TAG, "Scan aborted after OCR");
        g_scan_server.state = SCAN_STATE_DONE;
        return;
    }

    if (is_multiline) {
        /* 多行模式：进入等待状态 */
        g_scan_server.state = SCAN_STATE_MULTILINE_WAITING;
    } else {
        /* 单行模式：发送 OCR 结果，直接进入 TTS */
        pdk_msg_pub(PDK_MSG_SCAN_OCR_RESULT, (void *)datas->scan_ocr_text,
                    strlen(datas->scan_ocr_text) + 1);
        g_scan_server.state = SCAN_STATE_TTS_ORIGINAL;
    }
}
```

- [ ] **Step 2: Commit**

```bash
git add src/server/scan_server/scan_server.c
git commit -m "feat(scanpen): multiline OCR text concatenation in handle_state_ocr_done"
```

---

### Task 4: 实现 handle_state_multiline_waiting

**Files:**
- Modify: `src/server/scan_server/scan_server.c`

- [ ] **Step 1: 在 handle_state_ocr_done 之后添加 handle_state_multiline_waiting 函数**

```c
static void handle_state_multiline_waiting(void)
{
    LISA_LOGI(TAG, "Multiline waiting (timeout=%u ms)", g_scan_server.multiline_timeout_ms);

    /* 带超时等待：on_scan_start 会给 state_sem 并设置 state=SCANNING */
    BaseType_t ret = xSemaphoreTake(g_scan_server.state_sem,
                                     pdMS_TO_TICKS(g_scan_server.multiline_timeout_ms));

    if (ret == pdPASS) {
        /* 被唤醒：检查是新扫描还是 abort */
        if (g_scan_server.abort_flag) {
            LISA_LOGI(TAG, "Multiline waiting aborted");
            g_scan_server.state = SCAN_STATE_DONE;
            xSemaphoreGive(g_scan_server.state_sem);
            return;
        }

        /* on_scan_start 已设置 state=SCANNING 并亮灯，直接返回让状态机处理 */
        LISA_LOGI(TAG, "New scan line started, continuing multiline");
        xSemaphoreGive(g_scan_server.state_sem);
        return;
    }

    /* 超时：将拼接后的完整文本送入后续流程 */
    LISA_LOGI(TAG, "Multiline timeout, proceeding with full text");

    struct app_datas *datas = get_app_datas();
    if (datas && datas->scan_ocr_text[0]) {
        pdk_msg_pub(PDK_MSG_SCAN_OCR_RESULT, (void *)datas->scan_ocr_text,
                    strlen(datas->scan_ocr_text) + 1);
    }

    g_scan_server.state = SCAN_STATE_TTS_ORIGINAL;
    xSemaphoreGive(g_scan_server.state_sem);
}
```

- [ ] **Step 2: 在状态机 switch 中添加 MULTILINE_WAITING case**

在 `scan_server_task` 函数的 switch 语句中，`SCAN_STATE_OCR_DONE` case 之后添加：

```c
        case SCAN_STATE_MULTILINE_WAITING:
            handle_state_multiline_waiting();
            /* Note: handle_state_multiline_waiting gives semaphore itself */
            break;
```

- [ ] **Step 3: Commit**

```bash
git add src/server/scan_server/scan_server.c
git commit -m "feat(scanpen): implement multiline waiting state with timeout"
```

---

### Task 5: 修改 on_scan_start 支持多行继续和打断

**Files:**
- Modify: `src/server/scan_server/scan_server.c` (on_scan_start 函数，约 161-189 行)

- [ ] **Step 1: 在 on_scan_start 中添加头文件引用**

在文件顶部的 include 区域，确认已有以下头文件（用于调用 stop API）：

```c
#include "xtts/acomp_xtts.h"
#include "translation/acomp_translation.h"
```

如果没有，添加到 `#include "scan_xtts.h"` 之后。

- [ ] **Step 2: 替换 on_scan_start 函数**

```c
static void on_scan_start(void *unused, uint32_t msg_id, void *data, uint32_t len, void *user_data)
{
    (void)unused;
    (void)msg_id;
    (void)data;
    (void)len;
    (void)user_data;

    if (g_scan_server.runtime_mode == SCAN_RUNTIME_CALIBRATION) {
        LISA_LOGI(TAG, "Calibration stream start requested");
        g_scan_server.abort_flag = false;
        g_scan_server.stop_flag = false;
        g_scan_server.calib_state = SCAN_CALIB_STREAMING;
        xSemaphoreGive(g_scan_server.state_sem);
        return;
    }

    LISA_LOGI(TAG, "Scan start requested (state=%d)", g_scan_server.state);

    /* 多行等待中：正常继续下一行扫描 */
    if (g_scan_server.state == SCAN_STATE_MULTILINE_WAITING) {
        LISA_LOGI(TAG, "Multiline: new scan line");
        scan_led_set(true);
        g_scan_server.state = SCAN_STATE_SCANNING;
        g_scan_server.abort_flag = false;
        g_scan_server.stop_flag = false;
        xSemaphoreGive(g_scan_server.state_sem);
        return;
    }

    /* 打断：TTS 原文阶段 */
    if (g_scan_server.state == SCAN_STATE_TTS_ORIGINAL ||
        g_scan_server.state == SCAN_STATE_TTS_ORIGINAL_PLAYING) {
        LISA_LOGI(TAG, "Interrupting TTS original");
        acomp_xtts_stop();
        g_scan_server.abort_flag = true;
        return;
    }

    /* 打断：翻译阶段 */
    if (g_scan_server.state == SCAN_STATE_TRANSLATING) {
        LISA_LOGI(TAG, "Interrupting translation");
        acomp_translation_stop();
        g_scan_server.abort_flag = true;
        return;
    }

    /* 打断：翻译完成后 / TTS 译文阶段 */
    if (g_scan_server.state == SCAN_STATE_TRANSLATION_DONE ||
        g_scan_server.state == SCAN_STATE_TTS_TRANSLATED ||
        g_scan_server.state == SCAN_STATE_TTS_TRANSLATED_PLAYING) {
        LISA_LOGI(TAG, "Interrupting TTS translated");
        acomp_xtts_stop();
        g_scan_server.abort_flag = true;
        return;
    }

    /* 正常启动扫描（IDLE 或其他非活跃状态） */
    scan_led_set(true);

    g_scan_server.state = SCAN_STATE_SCANNING;
    g_scan_server.abort_flag = false;
    g_scan_server.stop_flag = false;
    g_scan_server.error = SCAN_ERR_NONE;

    /* 多行模式首次扫描：清空拼接缓冲区 */
    if (g_scan_server.tool_scan_mode_value == SCAN_CALIB_MODE_MULTILINE) {
        struct app_datas *datas = get_app_datas();
        if (datas) {
            datas->scan_ocr_text[0] = '\0';
        }
    }

    xSemaphoreGive(g_scan_server.state_sem);
}
```

- [ ] **Step 3: Commit**

```bash
git add src/server/scan_server/scan_server.c
git commit -m "feat(scanpen): multiline continue and interrupt logic in on_scan_start"
```

---

### Task 6: 修改各 handle 函数的 abort 处理——打断后进入新扫描

**Files:**
- Modify: `src/server/scan_server/scan_server.c` (handle_state_tts_original, handle_state_tts_original_playing, handle_state_translating, handle_state_translation_done, handle_state_tts_translated, handle_state_tts_translated_playing)

打断后需要：cleanup 当前算法 → 清空 scan_ocr_text → 亮灯 → 设置 state=SCANNING → 给 state_sem。

- [ ] **Step 1: 添加 abort-to-scanning 辅助函数**

在 `handle_state_scanning` 之前添加：

```c
static void abort_enter_new_scan(void)
{
    struct app_datas *datas = get_app_datas();
    if (datas) {
        datas->scan_ocr_text[0] = '\0';
        datas->scan_translation_text[0] = '\0';
    }
    scan_led_set(true);
    g_scan_server.abort_flag = false;
    g_scan_server.stop_flag = false;
    g_scan_server.state = SCAN_STATE_SCANNING;
    xSemaphoreGive(g_scan_server.state_sem);
}
```

- [ ] **Step 2: 修改 handle_state_tts_original 的 abort 处理**

将 `handle_state_tts_original` 中的 abort 检查（synthesize 调用之后）从：

```c
    if (g_scan_server.abort_flag) {
        LISA_LOGI(TAG, "Scan aborted during TTS original");
        scan_xtts_cleanup();
        g_scan_server.state = SCAN_STATE_DONE;
        return;
    }
```

改为：

```c
    if (g_scan_server.abort_flag) {
        LISA_LOGI(TAG, "Scan interrupted during TTS original, entering new scan");
        scan_xtts_cleanup();
        abort_enter_new_scan();
        return;
    }
```

- [ ] **Step 3: 修改 handle_state_tts_original_playing 的 abort 处理**

将 `handle_state_tts_original_playing` 中的 abort 检查从：

```c
    if (g_scan_server.abort_flag) {
        LISA_LOGI(TAG, "Scan aborted after TTS original");
        g_scan_server.state = SCAN_STATE_DONE;
        return;
    }
```

改为：

```c
    if (g_scan_server.abort_flag) {
        LISA_LOGI(TAG, "Scan interrupted after TTS original, entering new scan");
        abort_enter_new_scan();
        return;
    }
```

- [ ] **Step 4: 修改 handle_state_translating 的 abort 处理**

将 `handle_state_translating` 中的 abort 检查从：

```c
    if (g_scan_server.abort_flag) {
        LISA_LOGI(TAG, "Scan aborted during translation");
        scan_translation_cleanup();
        g_scan_server.state = SCAN_STATE_DONE;
        return;
    }
```

改为：

```c
    if (g_scan_server.abort_flag) {
        LISA_LOGI(TAG, "Scan interrupted during translation, entering new scan");
        scan_translation_cleanup();
        abort_enter_new_scan();
        return;
    }
```

- [ ] **Step 5: 修改 handle_state_translation_done 的 abort 处理**

将 `handle_state_translation_done` 中的 abort 检查从：

```c
    if (g_scan_server.abort_flag) {
        LISA_LOGI(TAG, "Scan aborted after translation");
        g_scan_server.state = SCAN_STATE_DONE;
        return;
    }
```

改为：

```c
    if (g_scan_server.abort_flag) {
        LISA_LOGI(TAG, "Scan interrupted after translation, entering new scan");
        abort_enter_new_scan();
        return;
    }
```

- [ ] **Step 6: 修改 handle_state_tts_translated 的 abort 处理**

将 `handle_state_tts_translated` 中的 abort 检查从：

```c
    if (g_scan_server.abort_flag) {
        LISA_LOGI(TAG, "Scan aborted during TTS translated");
        scan_xtts_cleanup();
        g_scan_server.state = SCAN_STATE_DONE;
        return;
    }
```

改为：

```c
    if (g_scan_server.abort_flag) {
        LISA_LOGI(TAG, "Scan interrupted during TTS translated, entering new scan");
        scan_xtts_cleanup();
        abort_enter_new_scan();
        return;
    }
```

- [ ] **Step 7: 修改 handle_state_tts_translated_playing 的 abort 处理**

将 `handle_state_tts_translated_playing` 中的 abort 检查从：

```c
    if (g_scan_server.abort_flag) {
        LISA_LOGI(TAG, "Scan aborted after TTS translated");
        g_scan_server.state = SCAN_STATE_DONE;
        return;
    }
```

改为：

```c
    if (g_scan_server.abort_flag) {
        LISA_LOGI(TAG, "Scan interrupted after TTS translated, entering new scan");
        abort_enter_new_scan();
        return;
    }
```

- [ ] **Step 8: Commit**

```bash
git add src/server/scan_server/scan_server.c
git commit -m "feat(scanpen): abort handlers enter new scan instead of DONE state"
```

---

### Task 7: 构建验证

**Files:**
- 无新文件

- [ ] **Step 1: 构建 scanpen 应用**

```bash
./build.sh -S ./apps/scanpen
```

Expected: 编译成功，无错误。

- [ ] **Step 2: 检查是否有新增 warning**

检查构建输出中是否有与 scan_server.c 相关的 warning。如有，修复后重新构建。

- [ ] **Step 3: Commit（如有修复）**

```bash
git add src/server/scan_server/
git commit -m "fix(scanpen): fix build warnings in multiline scan implementation"
```
