# ADB Shell Early Boot Log Caching

## 问题

ADB shell 日志依赖 USB 枚举完成后 host 端发起连接才能注册 `adb_shell` log backend。在此之前产生的启动日志无法通过 ADB 查看，导致早期启动阶段的日志丢失。

## 方案

在 `adb_shell.c` 中新增 early log 缓存机制：

- 使用 `SYS_INIT(SYS_INIT_LEVEL_PRE_DEVICES_INIT)` 在 `lisa_log_init()` 之后立即注册一个 `early_log` lisa_log backend
- 通过 `psram_malloc` 动态分配 buffer 缓存日志
- 缓存区满后丢弃新日志并递增丢失计数
- ADB shell 连接后 flush 缓存内容到 ADB，然后注销 backend 并 `psram_free` 释放内存

## 时序

```
entry()
  ├── lisa_log_init()                      ← mutex 创建，sys.log(UART) backend 注册
  ├── SYS_INIT_LEVEL_PRE_DEVICES_INIT     ← psram_malloc 分配 buffer，注册 early_log backend
  │     ↓ 从此刻起所有日志同时进 UART + buffer
  │     注: 此时 RTOS 未启动，LISA_LOG_CAN_LOCK() 返回 false，
  │         mutex 操作被跳过（与 lisa_log_init 自身运行环境一致）
  ├── SYS_INIT_LEVEL_PRE_KERNEL
  ├── vTaskStartScheduler()
  ├── SYS_INIT_LEVEL_POST_KERNEL
  ├── SYS_INIT_LEVEL_PRE_APPLICATION
  └── main() → platform_init() → user_usb_start()
        ↓ USB 枚举 ...
        ↓ ADB shell 连接
        └── shell_task()
              ├── lisa_log_backend_add("adb_shell", ...)
              ├── early_log_flush()
              │     ├── lisa_log_backend_remove("early_log")  ← 先注销，保证无并发回调
              │     ├── 输出 "--- early boot log (N dropped) ---"
              │     ├── 分块输出缓存内容（每块后 vTaskDelay 让 tx_stream 排空）
              │     ├── 输出 "--- end of early boot log ---"
              │     └── psram_free(buf), buf = NULL
              └── 正常工作
```

## 数据结构

```c
#if CONFIG_ADB_SHELL_EARLY_LOG

#include "sysheap.h"   /* psram_malloc / psram_free */
#include "sys_init.h"  /* SYS_INIT */

static struct {
    uint8_t *buf;           /* psram_malloc 分配的缓存区 */
    uint32_t size;          /* CONFIG_ADB_SHELL_EARLY_LOG_SIZE */
    uint32_t write_pos;     /* 当前写入位置 */
    uint32_t dropped;       /* 缓存满后丢弃的日志条数（每次 output 回调计为一条） */
    bool active;            /* 是否正在缓存 */
} early_log;

#endif
```

## 实现细节

### 1. early_log_output() — lisa_log backend 回调

在 `lisa_log_output()` 持有 `backend_list_mutex` 时被调用。但 `lisa_log_output()` 也可能从中断上下文调用（此时跳过 mutex），因此需要用临界区保护 `write_pos`：

```c
static void early_log_output(const uint8_t *log, uint32_t len, void *data)
{
    if (!early_log.active || !early_log.buf) {
        return;
    }

    UBaseType_t uxSavedInterruptStatus = taskENTER_CRITICAL_FROM_ISR();
    uint32_t remaining = early_log.size - early_log.write_pos;
    if (len <= remaining) {
        memcpy(early_log.buf + early_log.write_pos, log, len);
        early_log.write_pos += len;
    } else {
        early_log.dropped++;
    }
    taskEXIT_CRITICAL_FROM_ISR(uxSavedInterruptStatus);
}
```

注：`taskENTER_CRITICAL_FROM_ISR` / `taskEXIT_CRITICAL_FROM_ISR` 在任务上下文和中断上下文均可安全使用。在 RTOS 启动前等同于关闭/恢复中断。

### 2. early_log_init() — SYS_INIT 注册

```c
static int early_log_init(void)
{
    early_log.buf = psram_malloc(CONFIG_ADB_SHELL_EARLY_LOG_SIZE);
    if (!early_log.buf) {
        return -1;
    }
    early_log.size = CONFIG_ADB_SHELL_EARLY_LOG_SIZE;
    early_log.write_pos = 0;
    early_log.dropped = 0;
    early_log.active = true;
    lisa_log_backend_add("early_log", early_log_output, NULL);
    return 0;
}
SYS_INIT(early_log_init, SYS_INIT_LEVEL_PRE_DEVICES_INIT, 0);
```

### 3. early_log_flush() — ADB shell 连接后调用

在 `shell_task()` 中，`lisa_log_backend_add("adb_shell", ...)` 之后调用。

**Flush 顺序（线程安全）**：

1. **先注销 backend** — `lisa_log_backend_remove("early_log")` 内部获取 `backend_list_mutex`，返回后保证不会再有 `early_log_output` 调用
2. **设置 `active = false`** — 防御性标记
3. **输出头部** — `"--- early boot log (%d messages dropped) ---\r\n"`
4. **分块输出缓存** — 每次写入一块（如 256 字节），之间 `vTaskDelay(10)` 让 `shell_task` 主循环有机会排空 `tx_stream`
5. **输出尾部** — `"--- end of early boot log ---\r\n"`
6. **释放内存** — `psram_free(early_log.buf); early_log.buf = NULL;`

分块输出通过已注册的 `adb_shell_log_output()` 走 `shellWriteEndLine()` → `tx_stream` 路径。每块之间 yield 避免 tx_stream 溢出。

```c
static void early_log_flush(void)
{
    if (!early_log.buf) {
        return;
    }

    /* 1. 先注销，保证不再有并发回调 */
    lisa_log_backend_remove("early_log");
    early_log.active = false;

    /* 2. 输出头部 */
    char header[64];
    int hlen = snprintf(header, sizeof(header),
        "--- early boot log (%lu messages dropped) ---\r\n",
        (unsigned long)early_log.dropped);
    adb_shell_log_output((const uint8_t *)header, hlen, NULL);

    /* 3. 分块输出缓存内容 */
    uint32_t offset = 0;
    while (offset < early_log.write_pos) {
        uint32_t chunk = early_log.write_pos - offset;
        if (chunk > 256) {
            chunk = 256;
        }
        adb_shell_log_output(early_log.buf + offset, chunk, NULL);
        offset += chunk;
        vTaskDelay(pdMS_TO_TICKS(10));
    }

    /* 4. 输出尾部 */
    const char *footer = "--- end of early boot log ---\r\n";
    adb_shell_log_output((const uint8_t *)footer, strlen(footer), NULL);

    /* 5. 释放内存 */
    psram_free(early_log.buf);
    early_log.buf = NULL;
}
```

### 4. shell_task() 修改

在 `adb_shell.c` 的 `shell_task()` 中，注册 `adb_shell` backend 之后插入 flush 调用：

```c
lisa_log_backend_add("adb_shell", adb_shell_log_output, NULL);

#if CONFIG_ADB_SHELL_EARLY_LOG
early_log_flush();
#endif
```

### 5. Kconfig

在 `arcs-sdk/components/tinyusb-appclass/adb/Kconfig` 中新增：

```kconfig
config ADB_SHELL_EARLY_LOG
    bool "Cache early boot logs for ADB shell"
    default y
    depends on ADB_SHELL

config ADB_SHELL_EARLY_LOG_SIZE
    int "Early log buffer size in bytes"
    default 4096
    depends on ADB_SHELL_EARLY_LOG
    help
      Size of the PSRAM buffer for caching early boot logs.
      Typical boot log lines are 60-100 bytes, so 4096 bytes
      can hold ~40-65 lines. Increase if boot logs are truncated.
```

## 修改文件

| 文件 | 修改内容 |
|------|----------|
| `arcs-sdk/components/tinyusb-appclass/adb/adb_shell.c` | 新增 early_log 数据结构、output/init/flush 函数，shell_task 中调用 flush |
| `arcs-sdk/components/tinyusb-appclass/adb/Kconfig` | 新增 `CONFIG_ADB_SHELL_EARLY_LOG` 和 `CONFIG_ADB_SHELL_EARLY_LOG_SIZE` |

## 溢出策略

- 缓存区满时：丢弃整条新日志（不截断），递增 `dropped` 计数
- Flush 时输出: `"--- early boot log (N messages dropped) ---"`
- 保留最早的启动日志（通常诊断价值最高）

## 边界情况

- **ADB 从未连接**：buffer 常驻 PSRAM，不会自动释放。这是可接受的代价（默认 4KB）。
- **ADB 断开重连**：首次连接时 flush 并释放 buffer，后续重连无 early log 输出。
- **psram_malloc 失败**：`early_log_init` 返回 -1，不注册 backend，功能静默降级。
- **RTOS 启动前的 panic**：early_log 只注册了 `output` 回调（非 `output_panic`），panic 模式下的日志由 UART backend 处理。
