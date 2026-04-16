# PDK 消息框架重构方案

## 背景

项目已从单一的语音助手方案扩展为包含扫描笔、电动车等多种应用的 ARCS PDK（Product Software Development Kit）。现有的 `voice_msg` 命名已不再准确，需要重构为更通用的 `pdk_msg`。

## 重构目标

1. 将核心消息框架从 `voice_msg` 重命名为 `pdk_msg`
2. 更新所有消息域和事件的命名前缀
3. 更新项目文档，明确 PDK 定位
4. 提供兼容层，确保平滑迁移

## 命名映射

### API 函数

| 旧名称 | 新名称 |
|--------|--------|
| `pdk_msg_init()` | `pdk_msg_init()` |
| `pdk_msg_pub()` | `pdk_msg_pub()` |
| `pdk_msg_sub()` | `pdk_msg_sub()` |
| `pdk_msg_unsub()` | `pdk_msg_unsub()` |
| `voice_invoke()` | `pdk_invoke()` |
| `pdk_invoke_sync()` | `pdk_invoke_sync()` |

### 类型定义

| 旧名称 | 新名称 |
|--------|--------|
| `pdk_msg_cb_t` | `pdk_msg_cb_t` |
| `pdk_invoke_worker_t` | `pdk_invoke_worker_t` |
| `pdk_invoke_sync_worker_t` | `pdk_invoke_sync_worker_t` |
| `pdk_invoke_rsp` | `pdk_invoke_rsp` |

### 消息域

| 旧名称 | 新名称 |
|--------|--------|
| `PDK_DOMAIN_*` | `PDK_DOMAIN_*` |
| `PDK_MSG_ID()` | `PDK_MSG_ID()` |
| `PDK_MSG_DOMAIN()` | `PDK_MSG_DOMAIN()` |
| `PDK_MSG_EVT()` | `PDK_MSG_EVT()` |

### 消息事件

| 旧名称 | 新名称 |
|--------|--------|
| `PDK_MSG_SYSTEM_*` | `PDK_MSG_SYSTEM_*` |
| `PDK_MSG_WIFI_*` | `PDK_MSG_WIFI_*` |
| `PDK_MSG_BLE_*` | `PDK_MSG_BLE_*` |
| `PDK_MSG_BUTTON_*` | `PDK_MSG_BUTTON_*` |
| `PDK_MSG_WAKEUP_*` | `PDK_MSG_WAKEUP_*` |
| `PDK_MSG_CLOUD_*` | `PDK_MSG_CLOUD_*` |
| `PDK_MSG_PLAYER_*` | `PDK_MSG_PLAYER_*` |
| 等等... | 等等... |

## 文件重命名

### 框架核心

- `src/framework/pdk_msg.h` → `src/framework/pdk_msg.h`
- `src/framework/pdk_msg.c` → `src/framework/pdk_msg.c`
- `src/framework/voice_msg_structure.h` → `src/framework/pdk_msg_structure.h`

### 兼容层（保留）

- 新增 `src/framework/voice_msg_compat.h` - 提供旧 API 的兼容宏

## 实施步骤

### 阶段 1：创建新 API（不破坏现有代码）

1. 复制 `voice_msg.*` 为 `pdk_msg.*`
2. 在新文件中完成所有重命名
3. 更新 CMakeLists.txt 添加新文件

### 阶段 2：创建兼容层

1. 创建 `voice_msg_compat.h`
2. 使用宏将旧 API 映射到新 API
3. 在旧的 `pdk_msg.h` 中包含兼容层

### 阶段 3：迁移代码

1. 更新 `src/category/` 下的所有代码
2. 更新 `src/middleware/` 下的所有代码
3. 更新 `src/server/` 下的所有代码
4. 更新 `src/system/` 下的所有代码
5. 更新所有应用代码

### 阶段 4：更新文档

1. 更新 README.MD - 明确 PDK 定位
2. 更新 CLAUDE.md - 更新框架说明
3. 更新各应用的 README
4. 添加迁移指南

### 阶段 5：清理（可选）

1. 标记旧 API 为 deprecated
2. 在未来版本中移除兼容层

## 兼容性策略

为确保平滑迁移，提供以下兼容层：

```c
// voice_msg_compat.h
#ifndef __VOICE_MSG_COMPAT_H__
#define __VOICE_MSG_COMPAT_H__

#warning "pdk_msg API is deprecated, please use pdk_msg instead"

#include "pdk_msg.h"

// API 兼容宏
#define pdk_msg_init()        pdk_msg_init()
#define pdk_msg_pub           pdk_msg_pub
#define pdk_msg_sub           pdk_msg_sub
#define pdk_msg_unsub         pdk_msg_unsub
#define voice_invoke            pdk_invoke
#define pdk_invoke_sync       pdk_invoke_sync

// 类型兼容宏
#define pdk_msg_cb_t          pdk_msg_cb_t
#define pdk_invoke_worker_t   pdk_invoke_worker_t
// ... 更多类型映射

// 消息 ID 兼容宏
#define PDK_MSG_ID            PDK_MSG_ID
#define PDK_MSG_DOMAIN        PDK_MSG_DOMAIN
#define PDK_MSG_EVT           PDK_MSG_EVT

// 消息域兼容宏
#define PDK_DOMAIN_SYSTEM     PDK_DOMAIN_SYSTEM
// ... 更多域映射

// 消息事件兼容宏
#define PDK_MSG_SYSTEM_START  PDK_MSG_SYSTEM_START
// ... 更多事件映射

#endif
```

## 测试计划

1. 编译所有应用，确保无编译错误
2. 运行现有测试用例
3. 在实际硬件上测试各应用功能
4. 验证消息传递机制正常工作

## 风险评估

- **低风险**：使用兼容层，现有代码无需立即修改
- **中风险**：大量文件需要更新，可能遗漏部分引用
- **缓解措施**：分阶段实施，充分测试

## 时间估算

- 阶段 1-2：2 小时（创建新 API 和兼容层）
- 阶段 3：4-6 小时（迁移所有代码）
- 阶段 4：2 小时（更新文档）
- 测试验证：2-4 小时

总计：10-14 小时
