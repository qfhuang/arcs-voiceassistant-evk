# BT Shell 模块设计

## 概述

新增 `src/shell/cmd/bt.c`，提供一级 shell 命令用于验证 bt_manager 蓝牙模块功能，包括扫描、连接、音频流控制和状态查询。

## 命令列表

| 命令 | 参数 | 说明 |
|------|------|------|
| `bt_scan` | `[timeout_sec]` | 启动蓝牙设备扫描，默认 10 秒 |
| `bt_scan_stop` | 无 | 停止正在进行的扫描 |
| `bt_connect` | `<mac_addr>` | 连接指定 MAC 地址的蓝牙设备 |
| `bt_disconnect` | 无 | 断开当前蓝牙连接 |
| `bt_audio_start` | 无 | 启动 A2DP 音频流（I2S RX → BT） |
| `bt_audio_stop` | 无 | 停止 A2DP 音频流 |
| `bt_status` | 无 | 查看蓝牙连接状态、设备信息、播放状态 |

## 架构

### 依赖关系

```
bt.c (shell 命令)
  └─→ bt_manager.h (公开 API)
        ├─→ bt_manager_scan_start/stop
        ├─→ bt_manager_connect/disconnect
        ├─→ bt_manager_set_play_state
        ├─→ bt_manager_get_connected_info
        ├─→ bt_manager_is_connected
        ├─→ bt_manager_get_play_state
        └─→ bt_manager_get_auto_connect
```

### 文件结构

- **新建文件**: `src/shell/cmd/bt.c`
- **新建文件**: `src/shell/cmd/Kconfig`（BT_SHELL 配置项）
- **修改文件**: `src/shell/cmd/CMakeLists.txt`（添加条件编译）
- **修改文件**: `src/Kconfig`（source 新的 Kconfig）

## 详细设计

### 扫描功能

`bt_scan [timeout]`:
1. 调用 `bt_manager_init()` 注册回调（如尚未初始化）
2. 静态回调 `on_scan_result` 实时打印每个设备: `[%d] %s (%s) RSSI:%d Type:%d`
3. 静态回调 `on_scan_done` 打印: `Scan done, found %d devices`
4. 调用 `bt_manager_scan_start(timeout_sec)`，timeout 默认 10 秒

`bt_scan_stop`:
- 调用 `bt_manager_scan_stop()`

### 连接功能

`bt_connect <mac>`:
1. 验证 MAC 地址格式（XX:XX:XX:XX:XX:XX）
2. 注册 `on_state_change` 回调打印连接状态变化
3. 调用 `bt_manager_connect(mac_addr)`

`bt_disconnect`:
- 调用 `bt_manager_disconnect()`

### 音频流控制

`bt_audio_start`:
1. 检查 `bt_manager_is_connected()`，未连接则提示
2. 调用 `bt_manager_set_play_state(BT_PLAY_PLAYING)`
3. 日志打印启动结果

`bt_audio_stop`:
- 调用 `bt_manager_set_play_state(BT_PLAY_STOP)`

### 状态查询

`bt_status`:
- 打印连接状态（connected/disconnected）
- 若已连接：设备名、MAC 地址、电量
- 播放状态（stop/playing/paused）
- 自动连接开关状态

### 输出与日志

- **用户可见输出**: 使用 `printf()` 打印命令结果（与 ble.c/player.c 一致）
- **内部调试日志**: 使用 `LISA_LOGI(TAG, ...)`/`LISA_LOGE(TAG, ...)` 记录模块状态
- **错误处理**: 所有 bt_manager API 调用检查返回值，非零时 printf 错误码

```c
#define TAG "shell-bt"
#include "lisa_log.h"
```

### 命令注册

每个命令使用 `SHELL_EXPORT_CMD` 宏独立注册为一级命令：

```c
SHELL_EXPORT_CMD(
    SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
    bt_scan, bt_scan_handler, scan bluetooth devices);
```

### 条件编译

Kconfig 选项：

新建 `src/shell/cmd/Kconfig`：

```kconfig
config BT_SHELL
    bool "BT shell commands"
    depends on MIDDLEWARE_BT_MANAGER
    default y if MIDDLEWARE_BT_MANAGER
    help
      Enable BT shell commands for testing bt_manager functionality.
```

在 `src/Kconfig` 中添加 `rsource "shell/cmd/Kconfig"`。

CMakeLists.txt 条件编译（`src/shell/cmd/CMakeLists.txt`）：

```cmake
listenai_library_sources_ifdef(CONFIG_BT_SHELL bt.c)
```

### bt_manager 初始化策略

bt_manager_init() 内部有幂等保护（`s_initialized` 标志），重复调用直接返回 0。bt.c 在首次执行任何命令时调用 `bt_manager_init(&shell_cbs)` 注册 shell 专用回调。若应用层已先行初始化，init 会直接返回成功（但 shell 的回调不会覆盖应用回调——这是可接受的，因为 bt_manager 同时会通过 ebus 发布消息，shell 回调仅为补充输出）。回调函数通过 `printf()` 打印用户可见状态变化，通过 `LISA_LOGI` 记录调试信息。

## 测试验证

通过 ADB shell 手动执行命令序列：

```
bt_scan 15          # 扫描 15 秒
bt_connect AA:BB:CC:DD:EE:FF  # 连接
bt_status           # 确认连接成功
bt_audio_start      # 启动音频
bt_audio_stop       # 停止音频
bt_disconnect       # 断开
```
