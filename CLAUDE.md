# CLAUDE.md - 项目知识库

## 项目概述

**ARCS PDK（Product Software Development Kit）** - 基于 ARCS SDK 的产品解决方案软件开发包。

### 技术架构

- **平台**: RISC-V 架构（Nuclei）
- **SDK**: `arcs-sdk/` 提供底层 HAL、驱动、RTOS（Zephyr-based）
- **运行模式**:
  - **单核模式**: CP 独立运行全部功能（如 arcs-evb, scanpen）
  - **双核模式**: CP（通信处理器）+ AP（应用处理器），通过 IPC 通信（如 aopu-yuba, sunra-e-bike）

### 支持的应用类型

- **语音交互设备**: 智能音箱、语音助手（arcs-evb, aopu-yuba）
- **智能出行设备**: 电动车语音交互系统（sunra-e-bike）
- **智能办公设备**: 扫描笔（scanpen）
- **音频设备**: 音频播放录制（audio-play-rec）
- **自定义应用**: 基于 PDK 框架快速开发

## 构建系统

```bash
# 基本构建
./build.sh -S ./apps/<app-name>

# 常用选项
./build.sh -S ./apps/arcs-evb              # 构建 EVB 应用
./build.sh -S ./apps/aopu-yuba             # 构建 YUBA 双核应用
./build.sh -S ./apps/<app-name> -C         # 清理后重新构建
./build.sh -S ./apps/<app-name> -r         # Release 模式（去除 DEBUG_PATH）
./build.sh -S ./apps/<app-name> -v         # 显示详细编译命令
./build.sh -S ./apps/<app-name> -t menuconfig  # 打开 Kconfig 配置菜单
./build.sh -S ./apps/<app-name> -DBOARD=arcs_mini  # 指定板型

# 工具链: 自动从项目目录向上查找 listenai-dev-tools/（含 gcc, cmake, ninja）
# 环境变量: ARCS_BASE, NUCLEI_TOOLCHAIN_PATH, LISTENAI_TOOLS_PATH
```

构建产物在 `build/` 目录。

## 应用列表

| 应用 | 目录 | 类型 | 说明 |
|------|------|------|------|
| arcs-evb | `apps/arcs-evb` | 语音交互 | 语音助手 EVB 方案（单核，ROMFS） |
| aopu-yuba | `apps/aopu-yuba` | 语音交互 | 语音助手 YUBA 方案（双核 CP+AP） |
| sunra-e-bike | `apps/sunra-e-bike` | 智能出行 | 电动车语音交互方案（双核 CP+AP） |
| scanpen | `apps/scanpen` | 智能办公 | 扫描笔应用（单核） |
| audio-play-rec | `apps/audio-play-rec` | 音频设备 | 音频播放录制测试（MD5 校验） |
| remote-ap | `apps/remote-ap` | 系统组件 | AP 核独立应用（配合双核方案） |
| helloworld | `apps/helloworld` | 示例 | 最小示例应用 |

## 烧录 (ADB)

```bash
# 烧录流程
adb shell recovery          # 进入 recovery 模式
adb push <file> /RAW/NAND/<addr>  # 推送固件到指定分区地址
adb shell reboot hard       # 硬重启

# 分区表
# boot:     0x0
# ap:       0x40000
# resource: 0x100000
# algo:     0x200000
# wrap:     0x4d0000
# cp:       0x800000
```

## 源码架构 (src/)

```
src/
├── framework/          # PDK 消息框架
│   ├── pdk_msg.h       # 消息框架 API（通用，适用于所有应用）
│   ├── pdk_msg.c       # 消息框架实现
│   └── pdk_msg_structure.h  # 消息结构定义
├── category/           # 品类适配层（封装不同产品形态的差异）
│   ├── comm/           # 品类通用代码（app_datas, msgs, player_comm）
│   ├── evb/            # EVB 品类实现（语音助手单核）
│   ├── yuba/           # YUBA 品类实现（语音助手双核）
│   ├── ebike/          # 电动车品类实现
│   └── scanpen/        # 扫描笔品类实现
├── middleware/         # 26+ 中间件模块（硬件抽象和系统服务）
│   ├── audio/          # 音频采集与处理（ACMF）
│   ├── player/         # 播放器
│   ├── bt_manager/     # 蓝牙管理（BLE + BT Classic）
│   ├── button/         # 按键
│   ├── config/         # 配置管理
│   ├── display/        # 显示
│   ├── flash/          # Flash 存储
│   ├── fs/             # 文件系统
│   ├── kv/             # 键值存储
│   ├── led/            # LED 控制
│   ├── power/          # 电源管理
│   ├── romfs/          # ROMFS 文件系统
│   ├── tone/           # 提示音
│   ├── usb/            # USB
│   └── ...             # alarm, battery, inih, libc, rcmd_router, sdemmc, system, vendor_storage, video, workqueue
├── server/             # 应用服务层
│   └── lschat_server/  # LSChat 大模型云端服务（可选，含 MCP 工具）
├── shell/cmd/          # Shell 调试命令（app, ble, fs, heap, device, kv, player, sys, wifi 等）
├── system/             # 系统服务（平台初始化、WiFi、网络探测、远程日志）
└── utils/              # 工具库（base64, ring_buffer, uuid, event, pref, dlist, ico_codec）
```

## 模块 (modules/)

| 模块 | 说明 |
|------|------|
| **ebus** | 事件总线，轻量级发布/订阅消息机制 |
| **lschat** | 聆思大模型 SDK，云端语音交互 |
| **lisaui** | LVGL 封装，UI 组件与控件库 |

## 编码规范

- **语言**: C（C99/C11）
- **格式化**: `.clang-format`（BasedOnStyle: LLVM，4 空格缩进，120 字符行宽，Linux 风格花括号）
- **配置系统**: Kconfig + `prj.conf`（每个应用有自己的 prj.conf）
- **命名**: snake_case（函数、变量、文件名）

### PDK 消息框架

```c
// 订阅消息（所有应用都可以使用）
pdk_msg_sub(PDK_MSG_WIFI_CONNECTED, on_wifi_connected, user_data);

// 发布消息
pdk_msg_pub(PDK_MSG_WIFI_CONNECTED, data, len);

// 消息 ID 由 domain + event 组成
PDK_MSG_ID(domain, evt)  // (domain << 16) | evt
```

**消息域（适用范围）**:
- **通用域**: SYSTEM, INVOKE, POWER, PLATFORM, WIFI, BLE, BUTTON, PLAYER, RECORD
- **语音应用专用**: WAKEUP, CLOUD, ALARM, RECOGNIZED, PLAY_CONTROL

详见 `docs/architecture/message-framework.md`

### PDK 播放器框架

播放器框架提供：
- 提示音播放
- TTS 播放
- 音乐播放列表
- 音量控制

详见 `docs/architecture/player-framework.md`

## 技能命令

| 命令 | 说明 |
|------|------|
| `/build` | 构建项目 |
| `/flash` | 烧录固件到设备 |
| `/run-log` | 查看运行日志 |
| `/review` | 代码审查 |
| `/learn` | 学习项目知识 |
| `/coding` | 编码模式参考（ebus消息、AT命令、中间件、Kconfig） |
| `/commit` | Git提交（支持submodule独立/全量提交，提交前review） |
| `/test` | 运行sunra-e-bike AT命令功能测试（串口测试+ADB日志分析） |
| `/at-protocol` | AT命令协议定义（需求分析→命令设计→文档编写→协议审查） |

## 调试

- **实时日志**: `timeout 10 adb shell "" 2>&1` 捕获设备实时日志流（含 ANSI 颜色码）
- **ADB Shell**: `adb shell <cmd>` 执行设备内置命令，`adb shell help` 查看完整命令列表
- **常用命令**: `device get_device_id`、`wifi scan/connect`、`kv show/get/set`、`reboot`、`recovery`、`algo_restart`
- **J-Link (JTAG)**: 硬件调试器，支持断点、单步
- **串口**: 波特率 921600，用于日志输出和基本调试
- **远程日志**: remote_logger 支持远程日志采集

## 记忆系统

`memory/` 目录存放持久化知识文件：

| 文件 | 说明 |
|------|------|
| `MEMORY.md` | 记忆索引与摘要 |
| `build-patterns.md` | 构建模式与常见问题 |
| `debug-insights.md` | 调试经验与技巧 |
| `code-conventions.md` | 代码约定补充 |
| `app-knowledge.md` | 应用特定知识 |

## 关键文件速查

| 文件/目录 | 说明 |
|-----------|------|
| `build.sh` | 构建入口脚本 |
| `arcs-sdk/` | ARCS SDK（子模块） |
| `boards/aopu-yuba/` | YUBA 板型定义 |
| `modules/` | 第三方/独立模块（ebus, lschat, lisaui） |
| `tools/` | 辅助工具（音频处理, cskburn 烧录, romfs, MCP, 提示音） |
| `res/` | 资源文件 |
