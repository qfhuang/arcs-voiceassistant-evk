# ARCS SDK 示例编写规范

> 本文档定义了 ARCS SDK 中所有示例代码和文档的编写规范，适用于驱动、组件、网络等各类模块示例，确保所有示例风格统一、质量可控。

**版本**: 1.0
**日期**: 2025-01-15
**维护者**: ARCS SDK 团队

---

## 目录

1. [适用范围](#适用范围)
2. [代码编写规范](#代码编写规范)
3. [文档编写规范](#文档编写规范)
4. [目录结构规范](#目录结构规范)
5. [示例分类指南](#示例分类指南)
6. [审查清单](#审查清单)

---

## 适用范围

本规范适用于以下类型的示例：

| 示例类型 | 路径 | 说明 |
|---------|------|------|
| **设备驱动示例** | `samples/drivers/devices/` | LISA 设备驱动 API 示例 |
| **外设驱动示例** | `samples/drivers/` | 芯片外设驱动示例 |
| **组件示例** | `samples/modules/` | 系统组件和中间件示例 |
| **网络示例** | `samples/network/` | 网络协议和通信示例 |
| **应用示例** | `samples/` | 综合应用示例 |

---

## 代码编写规范

### 1. 文件头部规范

#### 1.1 版权声明（必需）

所有源文件必须包含版权声明：

```c
/*
 * Copyright (c) 2025, LISTENAI
 *
 * SPDX-License-Identifier: Apache-2.0
 */
```

**要点**:
- 使用当前年份
- 版权归属 LISTENAI
- 使用 Apache-2.0 许可证

#### 1.2 文件头文档（必需）

紧随版权声明后，使用 Doxygen 格式添加文件说明：

```c
/**
 * @file main.c
 * @brief {模块}示例 - {功能描述}
 *
 * 本示例演示如何使用 {模块} 实现以下功能：
 * 1. 功能点1
 * 2. 功能点2
 * 3. 功能点3
 */
```

**要点**:
- `@file`: 文件名
- `@brief`: 简短功能描述（一行）
- 多行说明：列出示例的主要功能点（3-5 条）

**示例**:
```c
/**
 * @file main.c
 * @brief 系统堆管理基础示例
 *
 * 本示例演示如何使用系统堆管理组件分配和释放内存：
 * 1. 从内部 SRAM 分配内存
 * 2. 从外部 PSRAM 分配内存
 * 3. 使用 calloc 分配并清零内存
 * 4. 使用 realloc 重新分配内存
 * 5. 查看堆使用统计信息
 */
```

### 2. 头文件包含规范

#### 2.1 包含顺序

```c
/* 1. 定义 LOG_TAG (如果使用 lisa_log) */
#define LOG_TAG "sample"

/* 2. 日志头文件 */
#include <lisa_log.h>

/* 3. 标准库头文件 */
#include <stdio.h>
#include <string.h>
#include <stdint.h>

/* 4. 模块特定头文件 */
#include "sysheap.h"
#include "lisa_device.h"

/* 5. 系统头文件 */
#include "FreeRTOS.h"
#include "task.h"
```

#### 2.2 LOG_TAG 定义

- **必需**: 使用日志系统的示例必须定义 `LOG_TAG`
- **命名**: 使用简短描述性名称（如 "sample", "gpio", "shell_sample"）
- **位置**: 在所有 `#include` 之前

```c
#define LOG_TAG "sample"
#include <lisa_log.h>
```

### 3. 日志输出规范

#### 3.1 使用 LISA 日志系统（强制）

所有示例必须使用 LISA 日志系统，禁止直接使用 `printf()`：

```c
/* 推荐 - 使用 LISA 日志 */
LISA_LOGI(LOG_TAG, "Device ready");
LISA_LOGE(LOG_TAG, "Error: init failed (code: %d)", ret);

/* 错误 - 直接使用 printf */
printf("Device ready\n");  // ❌ 不要这样
```

#### 3.2 日志级别使用

| 宏 | 用途 | 示例 |
|---|------|------|
| `LISA_LOGI()` | 一般信息 | 状态更新、操作成功 |
| `LISA_LOGW()` | 警告信息 | 非致命错误、异常状态 |
| `LISA_LOGE()` | 错误信息 | 失败操作、错误代码 |
| `LISA_LOGD()` | 调试信息 | 详细调试数据（慎用）|

#### 3.3 日志消息格式

- **语言**: 使用英文（保持日志输出国际化）
- **格式**: 清晰、简洁、描述性强
- **错误信息**: 必须包含错误代码或原因

```c
/* 好的日志 */
LISA_LOGI(LOG_TAG, "=== System Heap Example ===");
LISA_LOGI(LOG_TAG, "Allocated 256 bytes at: %p", ptr);
LISA_LOGE(LOG_TAG, "Error: allocation failed");
LISA_LOGE(LOG_TAG, "Error: device not ready (code: %d)", ret);

/* 不好的日志 */
LISA_LOGI(LOG_TAG, "分配内存成功");  // ❌ 使用中文
LISA_LOGE(LOG_TAG, "错误");          // ❌ 信息不明确
```

#### 3.4 Shell 输出特殊情况

对于 Shell 交互式命令，可以使用 `shellPrint()` 直接向用户输出：

```c
static int cmd_version(int argc, char **argv)
{
    Shell *shell = shellGetCurrent();

    /* Shell 输出 - 面向用户 */
    shellPrint(shell, "ARCS SDK Version: 1.0.0\n");

    /* 日志输出 - 面向开发者 */
    LISA_LOGI(LOG_TAG, "Display version information");
    return 0;
}
```

### 4. 函数和变量命名

#### 4.1 命名风格

- **函数**: 使用小写+下划线 `snake_case`
- **变量**: 使用小写+下划线 `snake_case`
- **宏定义**: 使用大写+下划线 `UPPER_CASE`
- **结构体**: 使用小写+下划线，后缀 `_t`

```c
/* 宏定义 */
#define LED_PIN        9
#define GPIO_DEVICE    "gpiob"

/* 函数 */
static void wifi_mgr_connection_cb(wifi_mgr_connection_info_t *info, void *arg)
{
    /* ... */
}

/* 变量 */
uint8_t *sram_buf;
lisa_device_t *gpio_dev;
```

#### 4.2 静态函数（推荐）

示例中的辅助函数应声明为 `static`，避免全局命名空间污染：

```c
/* 推荐 */
static int cmd_version(int argc, char **argv)
{
    /* ... */
}

/* 不推荐（除非需要被外部调用）*/
int cmd_version(int argc, char **argv)
{
    /* ... */
}
```

### 5. 代码注释规范

#### 5.1 注释语言

- **文件头注释**: 使用中文（便于理解）
- **函数文档**: 使用 Doxygen 中文注释
- **行内注释**: 使用中文（简洁明了）

```c
/**
 * @brief 显示版本信息命令
 *
 * 演示: 如何实现一个简单的无参数命令
 */
static int cmd_version(int argc, char **argv)
{
    Shell *shell = shellGetCurrent();

    /* 输出版本号 */
    shellPrint(shell, "ARCS SDK Version: 1.0.0\n");

    return 0;
}
```

#### 5.2 注释密度

- **关键操作**: 必须注释
- **复杂逻辑**: 必须注释
- **简单代码**: 无需过度注释

```c
/* 好的注释 */
/* 示例 1: 内部 SRAM 内存分配 */
uint8_t *sram_buf = inram_malloc(4, 256);

/* 解析地址(支持十进制和十六进制) */
addr = strtoul(argv[0], NULL, 0);

/* 过度注释（不推荐）*/
i++;  /* 自增 i */  // ❌ 显而易见的操作无需注释
```

### 6. 错误处理规范

#### 6.1 返回值检查（强制）

所有可能失败的函数调用必须检查返回值：

```c
/* 好的错误处理 */
uint8_t *buf = psram_malloc(1024);
if (!buf) {
    LISA_LOGE(LOG_TAG, "Error: allocation failed");
    return -1;
}

lisa_device_t *dev = lisa_device_get("gpio");
if (!lisa_device_ready(dev)) {
    LISA_LOGE(LOG_TAG, "Error: device not ready");
    return -1;
}

/* 不好的错误处理 */
uint8_t *buf = psram_malloc(1024);  // ❌ 未检查返回值
buf[0] = 0x00;  // 可能导致崩溃
```

#### 6.2 错误日志（强制）

错误发生时必须输出错误日志：

```c
int ret = lisa_gpio_configure(dev, pin, flags);
if (ret != 0) {
    LISA_LOGE(LOG_TAG, "Error: GPIO configuration failed (code: %d)", ret);
    return -1;
}
```

#### 6.3 资源清理

出错时必须清理已分配的资源：

```c
char *buffer = psram_malloc(64);
if (buffer) {
    /* 使用 buffer */

    char *new_buffer = psram_realloc(buffer, 128);
    if (new_buffer) {
        /* 使用 new_buffer */
        psram_free(new_buffer);
    } else {
        LISA_LOGE(LOG_TAG, "Error: realloc failed");
        psram_free(buffer);  /* ✓ 清理原始 buffer */
    }
}
```

### 7. 主函数规范

#### 7.1 标准主函数模式

```c
int main(int argc, char **argv)
{
    LISA_LOGI(LOG_TAG, "=== {Module} Example ===");

    /* 1. 初始化和配置 */
    int ret = device_init();
    if (ret != 0) {
        LISA_LOGE(LOG_TAG, "Error: initialization failed");
        return -1;
    }

    /* 2. 执行示例功能 */
    demo_feature1();
    demo_feature2();

    /* 3. 进入主循环（如果需要保持运行）*/
    LISA_LOGI(LOG_TAG, "=== Example completed ===");

    while (1) {
        vTaskDelay(pdMS_TO_TICKS(1000));
    }

    return 0;
}
```

#### 7.2 主函数要点

- **日志开始**: 使用统一的开始日志格式
- **日志结束**: 使用统一的结束日志格式
- **主循环**: 示例需要持续运行时使用 `while(1)` + `vTaskDelay()`
- **返回值**: 成功返回 0，失败返回 -1

### 8. 示例代码组织

#### 8.1 代码分段（推荐）

使用注释分隔不同的功能模块：

```c
/* ========== 示例1: 简单命令 ========== */

static int cmd_version(int argc, char **argv)
{
    /* ... */
}

SHELL_EXPORT_CMD(...);

/* ========== 示例2: 带参数命令 ========== */

static int cmd_echo(int argc, char **argv)
{
    /* ... */
}

SHELL_EXPORT_CMD(...);

/* ========== 主函数 ========== */

int main(int argc, char **argv)
{
    /* ... */
}
```

#### 8.2 代码简洁性原则

- **无测试代码**: 不要包含测试框架、性能测试等测试属性代码
- **功能聚焦**: 每个示例专注演示一个功能点
- **避免冗余**: 不要重复实现类似功能

```c
/* 好的示例 - 简洁聚焦 */
int main(int argc, char **argv)
{
    LISA_LOGI(LOG_TAG, "=== GPIO Output Example ===");

    /* 获取设备 */
    lisa_device_t *dev = lisa_device_get("gpio");

    /* 配置引脚 */
    lisa_gpio_configure(dev, LED_PIN, LISA_GPIO_OUTPUT);

    /* 切换 LED */
    while (1) {
        lisa_gpio_write_pin(dev, LED_PIN, 1);
        vTaskDelay(pdMS_TO_TICKS(1000));
        lisa_gpio_write_pin(dev, LED_PIN, 0);
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

/* 不好的示例 - 包含测试代码 */
int main(int argc, char **argv)
{
    /* ❌ 性能测试 */
    uint32_t start = get_tick();

    /* ❌ 循环测试多个场景 */
    for (int i = 0; i < 100; i++) {
        test_case_1();
        test_case_2();
    }

    /* ❌ 统计输出 */
    print_statistics();
}
```

### 9. 平台兼容性

#### 9.1 板级配置支持

对于不同板型有差异的配置，使用条件编译：

```c
/*
    为满足不同板型示例场景，重定向设备的 pinmux 配置
*/
#ifdef CONFIG_BOARD_ARCS_EVB
void lisa_gpiob_pinmux()
{
    IOMuxManager_PinConfigure(CSK_IOMUX_PAD_B, LED_PIN, CSK_IOMUX_FUNC_DEFAULT);
}
#endif
```

---

## 文档编写规范

### 1. 文档结构（基础示例）

基础示例的标准文档结构：

```markdown
# {模块} {功能}示例

## 功能说明

{1-2 句话简要说明示例的核心功能}

## 硬件连接

- **引脚**: 功能说明

或：

无需外部连接，{模块}为芯片内部资源。

## 示例内容

1. 步骤1
2. 步骤2
3. 步骤3

## 编译运行

\`\`\`bash
./build.sh -C -DBOARD=arcs_evb
\`\`\`

## 预期输出

\`\`\`
[I][sample] === Example Output ===
...
\`\`\`

## 核心 API

| API | 说明 |
|-----|------|
| `api_name()` | 功能说明 |

## 关键代码

\`\`\`c
/* 代码片段 */
\`\`\`

## 注意事项

1. **关键点1**: 说明
2. **关键点2**: 说明
```

### 2. 文档结构（高级示例）

复杂示例的扩展文档结构：

```markdown
# {模块} {功能}示例（{模式/特性说明}）

## 功能说明

{简要说明核心功能}

### 新特性（可选）

- **特性1**: 说明
- **特性2**: 说明

## 硬件连接

...

## 使用场景（可选）

{说明适用场景和技术选型}

## 示例步骤

1. 步骤1
2. 步骤2

## 编译运行

...

## 预期输出

...

## 核心 API

...

## {功能}说明（可选）

{详细说明工作原理}

## 关键代码

...

## 配置说明（可选）

### 配置项1
- 说明

### 配置项2
- 说明

## 注意事项

...
```

### 3. 章节编写规范

#### 3.1 标题（H1）

**格式**: `# {模块} {功能描述}示例{（可选附加说明）}`

**规则**:
- 使用模块名称（如：LISA GPIO、系统堆管理、HTTP）
- 功能描述简洁（如：基础输出、内存分配）
- 可选附加说明用括号（如：DMA 模式、中断模式）

**示例**:
```markdown
# LISA GPIO 基础输出示例
# 系统堆管理基础示例
# LISA Shell 使用示例
# LISA UART 同步接收示例（DMA 模式）
```

#### 3.2 功能说明（H2，必需）

**内容要求**:
- 第一段：1-2 句话简要说明核心功能
- 第二段（可选）：补充技术特点或底层实现

```markdown
## 功能说明

演示如何使用系统堆管理组件分配和释放内存，包括内部 SRAM 和外部 PSRAM 的基本操作。
```

#### 3.3 硬件连接（H2，必需）

**格式**:
- 有外部连接：列出引脚和功能
- 无外部连接：明确说明

```markdown
## 硬件连接

- **PB09**: LED 控制引脚（外接 LED 与限流电阻）
- **PA20**: UART2 RX（接收）

连接到 PC 串口工具，配置为 **115200, 8N1, 无流控**
```

```markdown
## 硬件连接

无需外部连接，系统堆为芯片内部资源。
```

#### 3.4 示例内容/示例步骤（H2，必需）

使用有序列表，3-6 个步骤为宜：

```markdown
## 示例内容

1. 从内部 SRAM 分配 256 字节内存
2. 从外部 PSRAM 分配 1024 字节内存
3. 使用 `psram_calloc()` 分配并清零内存
4. 使用 `psram_realloc()` 重新分配内存
5. 查看堆使用统计信息
```

#### 3.5 编译运行（H2，必需）

标准编译命令：

```markdown
## 编译运行

\`\`\`bash
./build.sh -C -DBOARD=arcs_evb
\`\`\`
```

#### 3.6 预期输出（H2，必需）

展示实际日志输出，使用代码块：

```markdown
## 预期输出

\`\`\`
[I][sample] === System Heap Example ===
[I][sample] Allocated 256 bytes at: 0x2005a100
[I][sample] Data: Hello from SRAM
...
\`\`\`
```

**要点**:
- 使用实际日志格式（包含 `[I][sample]` 前缀）
- 如有多个输出源，分段说明：

```markdown
## 预期输出

**终端输出:**
\`\`\`
[I][sample] === Example ===
\`\`\`

**LED 状态:**
- LED 每秒切换一次亮灭状态
```

#### 3.7 核心 API（H2，推荐）

使用表格列出关键 API：

```markdown
## 核心 API

| API | 说明 |
|-----|------|
| `inram_malloc()` | 从内部 SRAM 分配内存 |
| `psram_malloc()` | 从 PSRAM 分配内存 |
| `heap_summary_info()` | 打印堆统计信息 |
```

#### 3.8 关键代码（H2，推荐）

展示重要代码片段，添加注释：

```markdown
## 关键代码

\`\`\`c
/* SRAM 内存分配（4 字节对齐）*/
uint8_t *sram_buf = inram_malloc(4, 256);
if (sram_buf) {
    strcpy((char *)sram_buf, "Hello from SRAM");
    inram_free(sram_buf);
}

/* 查看堆统计 */
heap_summary_info();
\`\`\`
```

#### 3.9 配置说明（H2，可选）

说明相关配置项：

```markdown
## 配置说明

### 堆大小配置

在 Kconfig 中可配置堆大小：

- **`CONFIG_HEAP_SIZE`**: 内部 SRAM 堆大小，默认 0x5000 (20KB)
- **`CONFIG_PSRAM_HEAP_SIZE`**: PSRAM 堆大小，默认 0x20000 (128KB)
```

#### 3.10 注意事项（H2，推荐）

列出 3-5 条关键注意事项：

```markdown
## 注意事项

1. **返回值检查**: 分配内存后务必检查返回值是否为 NULL，防止使用无效指针
2. **内存释放**: 使用完毕后及时释放内存，避免内存泄漏
3. **对齐参数**: `align` 参数必须是 2 的幂次方，否则会导致对齐错误
4. **自动初始化**: 系统堆在 main 函数前自动初始化，无需手动调用
5. **线程安全**: 所有堆分配接口都是线程安全的，可在多任务环境下使用
```

### 4. 格式规范

#### 4.1 Markdown 格式

- **代码块**: 必须指定语言（c, bash 等）
- **API 名称**: 使用反引号 \`api_name()\`
- **关键词**: 使用粗体 **关键词**
- **列表缩进**: 子列表使用 2 空格缩进

#### 4.2 语言风格

- **简洁明了**: 直击重点，避免冗长
- **技术准确**: 使用准确的技术术语
- **一致性**: 同一概念保持术语统一

#### 4.3 中英文混排

- 中英文之间无需空格（除非完整英文句子）
- API 名称、配置项名称使用英文
- 描述性文字使用中文

**示例**:
```markdown
使用 `lisa_gpio_configure()` 配置引脚为输出模式。（✓）
使用 `lisa_gpio_configure()` 配置引脚为输出模式 。（✓）
使用`lisa_gpio_configure()`配置引脚为输出模式。（可接受）
```

---

## 目录结构规范

### 1. 标准示例目录

每个示例应包含以下文件：

```
sample_name/
├── CMakeLists.txt       # CMake 构建配置
├── Kconfig              # Kconfig 配置文件
├── README.md            # 示例文档（必需）
├── build.sh             # 构建脚本
├── prj.conf             # 项目配置
├── sample.yaml          # 示例元数据（可选）
└── src/
    └── main.c           # 主程序源码
```

### 2. 复杂示例目录

包含多个子示例的目录结构：

```
module_name/
├── README.md            # 模块总览文档
├── basic/               # 基础示例
│   ├── README.md
│   ├── src/main.c
│   └── ...
├── advanced/            # 高级示例
│   ├── README.md
│   ├── src/main.c
│   └── ...
└── dma/                 # DMA 模式示例
    ├── README.md
    ├── src/main.c
    └── ...
```

### 3. 文件命名规范

- **源文件**: `main.c`（主程序）、`{module}.c`（模块实现）
- **头文件**: `{module}.h`
- **文档**: `README.md`（必须大写）
- **脚本**: `build.sh`

---

## 示例分类指南

### 1. 设备驱动示例（samples/drivers/devices/）

**特点**:
- 使用 LISA 设备驱动 API
- 遵循《设备驱动示例文档编写规范.md》
- 注重硬件连接说明
- 包含验证方法

**文档重点**:
- 硬件连接详细
- 引脚功能明确
- 参数配置完整
- 验证方法清晰

### 2. 组件示例（samples/modules/）

**特点**:
- 演示系统组件或中间件
- 可能无硬件依赖
- 注重 API 使用方法
- 包含配置说明

**文档重点**:
- 功能说明详细
- API 使用示例
- 配置选项说明
- 使用场景说明

**代表示例**:
- `sys_heap`: 系统堆管理
- `lisa_shell`: Shell 命令系统
- `lvgl`: GUI 组件

### 3. 网络示例（samples/network/）

**特点**:
- 涉及网络协议
- 需要网络环境配置
- 包含连接建立过程
- 注重错误处理

**文档重点**:
- 网络环境配置
- 连接参数说明
- 错误处理方式
- 测试方法

**代表示例**:
- `http`: HTTP 客户端
- `wifi_manager`: WiFi 管理
- `websocket`: WebSocket 通信

### 4. 应用示例（samples/）

**特点**:
- 综合多个组件
- 演示实际应用场景
- 代码相对复杂
- 包含完整流程

**文档重点**:
- 应用场景说明
- 架构设计说明
- 使用流程详细
- 扩展指南

---

## 审查清单

在提交示例前，请确认以下各项：

### 代码审查

- [ ] 包含版权声明（LISTENAI, Apache-2.0）
- [ ] 包含文件头文档（@file, @brief）
- [ ] 定义 LOG_TAG（如使用日志）
- [ ] 使用 LISA_LOGI/LOGE 而非 printf
- [ ] 日志消息使用英文
- [ ] 所有函数调用检查返回值
- [ ] 错误情况输出错误日志
- [ ] 资源正确释放（内存、设备等）
- [ ] 注释使用中文，清晰易懂
- [ ] 代码简洁，无测试代码
- [ ] 主函数包含统一的开始/结束日志
- [ ] 命名规范（snake_case 函数/变量）

### 文档审查

- [ ] 标题格式正确
- [ ] 功能说明简洁明了（1-2 句）
- [ ] 硬件连接信息完整
- [ ] 示例步骤清晰有序（3-6 步）
- [ ] 编译命令正确
- [ ] 预期输出与代码一致
- [ ] API 名称使用反引号
- [ ] 代码块指定语言类型
- [ ] 注意事项包含关键限制（3-5 条）
- [ ] 无拼写或格式错误
- [ ] 文档与代码完全匹配

### 文件结构

- [ ] 包含 README.md
- [ ] 包含 CMakeLists.txt
- [ ] 包含 prj.conf
- [ ] 包含 build.sh
- [ ] src/main.c 存在
- [ ] 文件命名符合规范

### 功能验证

- [ ] 代码可以成功编译
- [ ] 运行结果与文档一致
- [ ] 错误处理正常工作
- [ ] 日志输出清晰可读

---

## 最佳实践建议

### 1. 从简单到复杂

为同一模块提供多个示例时，按复杂度组织：

```
lisa_uart/
├── basic/          # 基础收发
├── interrupt/      # 中断模式
├── dma/            # DMA 模式
└── async/          # 异步模式
```

### 2. 代码可读性优先

- 使用描述性变量名
- 添加适当注释
- 保持函数简短
- 逻辑清晰明了

### 3. 错误处理优先

- 所有可能失败的操作都要检查
- 提供清晰的错误信息
- 正确清理资源

### 4. 文档与代码同步

- 修改代码时同步更新文档
- 确保预期输出真实可信
- 代码片段直接从源码复制

### 5. 用户友好

- 提供清晰的使用说明
- 包含常见问题解答
- 说明适用场景
- 提供扩展建议

---

## 参考文档

- [设备驱动示例文档编写规范.md](samples/drivers/devices/设备驱动示例文档编写规范.md)
- 参考示例：
  - [sys_heap](samples/modules/sys_heap/)
  - [lisa_shell](samples/modules/lisa_shell/)
  - [lisa_gpio](samples/drivers/devices/lisa_gpio/)
  - [lisa_adc](samples/drivers/devices/lisa_adc/)

---

## 版本历史

| 版本 | 日期 | 说明 |
|------|------|------|
| 1.0 | 2025-01-15 | 初始版本，整合驱动、组件、网络示例规范 |

---

**维护者**: ARCS SDK 团队
**联系方式**: sdk@listenai.com
**最后更新**: 2025-01-15
