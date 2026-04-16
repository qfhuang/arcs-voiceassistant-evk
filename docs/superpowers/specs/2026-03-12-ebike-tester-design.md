# 二轮车语音模块测试工装 — 设计文档

## 版本记录

| 版本 | 日期 | 说明 |
|------|------|------|
| V1.0 | 2026-03-12 | 初始版本 |
| V1.1 | 2026-03-13 | 补充 USB/ADB 支持、cAT 框架统一使用、I2S 采样率约束、不修改被测工程约束 |

---

## 1. 概述

### 1.1 背景

二轮车项目中，AI Module（语音模块）通过 Uart + I2S 与仪表屏 SOC 交互。开发阶段仪表屏 SOC 硬件尚未就绪或不便使用，需要一个测试工装替代仪表屏角色，方便开发人员调试 AI Module 的各项功能。

### 1.2 目标

基于 ARCS 芯片平台，开发一个测试工装固件，**模拟仪表屏 SOC 的角色**：
- 通过 **Uart** 向 AI Module 发送 AT 命令，接收 URC 上报
- 通过 **I2S** 与 AI Module 进行双向音频传输
- 通过 **蓝牙 Sink 模式**连接手机，接收手机音乐/通话音频作为音频源
- 通过 **AT 命令**控制 AI Module 连接蓝牙耳机，实现 **手机→工装→AI Module→耳机** 全链路音频验证

### 1.3 约束

- **不修改被测工程**：不改变 sunra-e-bike（AI Module）的源码、AT 协议、通讯协议，严格按照现有协议规范设计测试工装
- **协议一致性**：工装使用 cAT 框架处理 AT 命令，与被测 AI Module 技术栈统一
- **I2S 硬件限制**：I2S 仅支持 8kHz、16kHz、48kHz 采样率，不支持 44100Hz

### 1.4 定位

**开发调试辅助工具**。开发者通过 **ADB Shell** 命令行操作工装，手动或半自动测试 AI Module 功能。

### 1.5 硬件

复用 sunra-e-bike 同板型硬件，刷测试工装固件即可使用。

---

## 2. 系统架构

### 2.1 物理连接

```
手机 ←—[BT A2DP/HFP]—→ 测试工装(Sink) ←—[I2S+GPIO]—→ AI Module(被测) ←—[BT Source]—→ 蓝牙耳机
                                          ←—[Uart]————→
                            ↑
                        [USB ADB]
                            ↓
                      开发者 PC (adb shell)
```

### 全链路音频通路

```
播音链路（下行）：手机音乐/通话 → [A2DP/HFP] → 工装 → [I2S TX] → AI Module → [BT Source] → 蓝牙耳机播放
录音链路（上行）：蓝牙耳机 MIC → [BT Source] → AI Module → [I2S RX] → 工装 → [HFP] → 手机通话
```

> **验证目标**：最终从蓝牙耳机听到手机播放的音乐/通话，实现 手机→工装→AI Module→耳机 的全链路验证。

### 2.2 角色对比

| | 真实产品中的仪表屏 SOC | 测试工装 |
|---|---|---|
| **蓝牙角色** | 通过 BLE 连手机（控制） | 通过经典蓝牙 Sink 连手机（音频） |
| **音频来源** | 手机 BLE→仪表屏→I2S→AI Module→BT→耳机 | 手机 A2DP→工装→I2S→AI Module→BT→耳机 |
| **AT 命令** | 仪表屏应用逻辑自动发送 | 开发者通过 ADB Shell 手动发送 |
| **通话** | 仪表屏检测来电→通知 AI Module | 手机 HFP→工装检测来电→AT 通知 AI Module |
| **I2S 方向** | 双向（播音+录音） | 双向（播音+录音） |

### 2.3 关键差异

真实产品中，手机音频经 BLE 到仪表屏再经 I2S 到 AI Module。测试工装**简化了这条链路**：手机音频经经典蓝牙 A2DP 直接到工装，再经 I2S 转发给 AI Module。效果等价，但不需要依赖仪表屏的 BLE 协议栈。

---

## 3. 软件模块设计

### 3.1 工程结构

工装作为 sunra-e-bike 的子项目，共享板型定义和 AT 协议。

```
apps/sunra-e-bike/
├── src/                        # AI Module 源码（不变）
├── boards/                     # 板型定义（共享）
├── docs/                       # 文档（共享）
├── prj.conf                    # AI Module 配置
├── CMakeLists.txt              # AI Module 构建
└── tester/                     # 测试工装
    ├── CMakeLists.txt          # 工装构建入口
    ├── prj.conf                # 工装配置（BT Sink 等）
    └── src/
        ├── main.c              # 入口，初始化各模块
        ├── tester_bt.c/.h      # 蓝牙 Sink 管理
        ├── tester_i2s.c/.h     # I2S 音频桥接
        ├── tester_at.c/.h      # AT 命令发送/URC 解析
        ├── tester_mode.c/.h    # 模式管理状态机
        └── shell_cmds.c        # Shell 命令注册
```

构建命令：

```bash
./build.sh -S ./apps/sunra-e-bike/tester
```

### 3.2 模块职责

| 模块 | 职责 | 依赖 |
|------|------|------|
| **tester_bt** | 蓝牙 Sink 初始化、手机配对/连接管理、A2DP 音频流接收、HFP 通话管理 | lisa_bluetooth（Sink 配置） |
| **tester_i2s** | I2S master 配置、BT 音频→I2S TX（播音给 AI Module）、I2S RX→BT 音频（录音回传手机） | lisa_i2s |
| **tester_at** | 使用 cAT 框架管理 Uart（921600 8N1），AT 命令格式化发送、响应（OK/ERROR）解析、URC 回调分发、超时处理（默认 5 秒）。与被测 AI Module 使用相同的 cAT 框架，保持技术栈统一 | lisa_uart, cAT 框架 (cat_uart_adapter) |
| **tester_mode** | 维护当前工作模式状态，模式切换时协调 BT/I2S/AT 行为 | tester_bt, tester_i2s, tester_at |
| **shell_cmds** | 注册所有 Shell 命令，将用户输入转为模块调用 | 所有模块 |

### 3.3 数据流

```
[手机音乐] --A2DP--> tester_bt --PCM--> tester_i2s --I2S TX--> [AI Module] --BT Source--> [蓝牙耳机播放]
[手机通话] --HFP---> tester_bt --PCM--> tester_i2s --I2S TX--> [AI Module] --BT Source--> [蓝牙耳机播放]
[蓝牙耳机MIC] --BT Source--> [AI Module] --I2S RX--> tester_i2s --PCM--> tester_bt --HFP--> [手机通话]

[开发者 adb shell] --> shell_cmds --> tester_at --Uart TX--> [AI Module AT 输入]
[AI Module URC] --Uart RX--> tester_at(cAT) --解析打印--> [开发者 adb shell 控制台]
```

---

## 4. Shell 命令设计

### 4.1 蓝牙命令（bt）— 控制工装自身蓝牙

| 命令 | 说明 |
|------|------|
| `bt scan [timeout]` | 扫描周围手机，默认 10 秒 |
| `bt connect <addr>` | 连接指定手机 |
| `bt disconnect` | 断开当前手机 |
| `bt info` | 查看已连接手机信息 |
| `bt status` | 查看蓝牙状态（连接/断开、A2DP/HFP 状态） |

### 4.2 AT 透传命令（at）

| 命令 | 说明 |
|------|------|
| `at send <raw_cmd>` | 直接发送原始 AT 命令，如 `at send AT+MODE?` |
| `at log [on/off]` | 开关 URC 实时打印（默认开启） |

### 4.3 模式快捷命令（mode）

| 命令 | 说明 |
|------|------|
| `mode get` | 查询 AI Module 当前模式（发送 `AT+MODE?`） |
| `mode voice` | 切换语音模式（发送 `AT+MODE=0`） |
| `mode music` | 切换音乐导航模式（发送 `AT+MODE=1`） |
| `mode call` | 切换通话模式（发送 `AT+MODE=2`） |

> 模式 3（升级模式）和模式 4（产测模式）可通过 `at send AT+MODE=3` / `at send AT+MODE=4` 访问。

### 4.4 语音交互快捷命令（voice）

| 命令 | 说明 |
|------|------|
| `voice init [user] [vehicle]` | 初始化语音服务（发送 `AT+VOICEINIT`） |
| `voice start` | 发起语音对话（发送 `AT+VOICESTART`） |
| `voice stop` | 强制结束对话（发送 `AT+VOICESTOP`） |
| `voice erm` | 停止语音服务（发送 `AT+VOICEERM`） |
| `voice mode <0/1>` | 设置对话模式（单次/连续，发送 `AT+VOICEMODE`） |

### 4.5 音频控制命令（audio）

| 命令 | 说明 |
|------|------|
| `audio i2s [rate] [bits] [ch]` | 配置/查询 I2S 参数（发送 `AT+I2SCFG`） |
| `audio volume [level]` | 设置/查询 AI Module 播放音量（发送 `AT+VOLUME`） |
| `audio gain [analog] [digital]` | 设置/查询播放增益（发送 `AT+DEVVOLGAIN`） |
| `audio micgain [analog] [digital]` | 设置/查询录音增益（发送 `AT+DEVMICGAIN`） |
| `audio play <0/1/2>` | 同步播放状态给 AI Module：0=停止 1=播放 2=暂停（发送 `AT+BTPLAY`） |
| `audio loopback [on/off]` | I2S 回环测试（TX 输出直接接 RX 输入验证） |

### 4.6 蓝牙管理快捷命令（btm）— 操作 AI Module 的蓝牙

| 命令 | 说明 |
|------|------|
| `btm scan [timeout]` | 让 AI Module 扫描蓝牙设备（发送 `AT+BTSCAN`） |
| `btm connect <addr>` | 让 AI Module 连接蓝牙耳机（发送 `AT+BTCONN`） |
| `btm disconnect` | 让 AI Module 断开蓝牙耳机 |
| `btm info` | 查询 AI Module 已连接蓝牙信息 |

### 4.7 系统命令（sys）

| 命令 | 说明 |
|------|------|
| `sys status` | 一次性打印所有状态（BT 连接、当前模式、I2S 配置、音频状态） |
| `sys version` | 打印工装固件版本，并查询 AI Module 版本（发送 `AT+OTAVER?`） |

### 4.8 设计原则

- `bt` 开头的命令控制**工装自身的蓝牙**（Sink 连手机）
- `btm` 开头的命令控制**AI Module 的蓝牙**（Source 连耳机），本质是 AT 命令的快捷方式
- `at send` 提供原始透传能力，覆盖所有未封装的命令
- URC 上报默认实时打印到 Shell 控制台，开发者随时可见 AI Module 状态变化

---

## 5. 蓝牙 Sink 与 I2S 桥接

### 5.1 蓝牙配置差异

| 配置项 | sunra-e-bike (AI Module) | tester (工装) |
|--------|--------------------------|---------------|
| `CONFIG_BT_CLASSIC_ROLE_SOURCE` | y | n |
| `CONFIG_BT_CLASSIC_ROLE_SINK` | n | y |
| `CONFIG_LISA_BLUETOOTH_DEVICE_NAME` | `"ARCS_BT_SOURCE"` | `"ARCS_TESTER"` |
| A2DP 角色 | Source（向耳机发音频） | Sink（从手机收音频） |
| HFP 角色 | HF（免提端） | AG（网关端，模拟车机）注1 |

> **注1：HFP 角色说明**：在真实产品中，手机(AG)→仪表屏→AI Module(HF)。测试工装需要同时扮演两个角色：对手机侧作为 HF 接收来电音频，对 AI Module 侧作为概念上的"仪表屏"通知来电事件。工装通过检测手机 HFP 来电事件，自动向 AI Module 发送 `AT+MODE=2` 切换通话模式，并通过 I2S 桥接通话音频。

### 5.2 I2S 主从关系

| 设备 | I2S 角色 | 说明 |
|------|----------|------|
| 测试工装 | Master | 提供 BCLK/LRCK 时钟 |
| AI Module（被测） | Slave | 跟随工装时钟 |

> I2S 主从配置必须匹配，否则无音频输出。AI Module 侧已配置为 I2S Slave（`CONFIG_LISA_I2S1`）。

### 5.3 音频桥接架构

```
                    tester_i2s 模块
                ┌─────────────────────┐
手机 A2DP ──→ PCM ──→ │ 重采样(可选) → I2S TX │ ──→ AI Module 播音输入
                │                     │
手机 HFP  ←── PCM ←── │ I2S RX → 重采样(可选) │ ←── AI Module 录音输出
                └─────────────────────┘
```

### 5.4 采样率处理

> **硬件限制**：I2S 仅支持 **8kHz、16kHz、48kHz**，不支持 44100Hz。

| 场景 | BT 侧采样率 | I2S 侧采样率 | 处理 |
|------|------------|-------------|------|
| A2DP 音乐 | 44.1kHz/48kHz | 配置为 **48kHz** | I2S 不支持 44.1kHz，统一使用 48kHz。SBC 解码后需软件重采样到 48kHz |
| HFP 通话下行 | 8kHz/16kHz | 配置为 8kHz 或 16kHz | 直出，与 AI Module 的 `AT+I2SCFG` 匹配 |
| HFP 通话上行 | 8kHz/16kHz | I2S RX 8kHz/16kHz | 直出 |

### 5.5 模式联动

当工装收到手机事件时，自动协调：

| 手机事件 | 工装动作 |
|----------|----------|
| A2DP 开始播放 | 发送 `AT+BTPLAY=1` 给 AI Module，I2S 开始转发 |
| A2DP 暂停 | 发送 `AT+BTPLAY=2`，I2S 暂停转发 |
| HFP 来电 | Shell 打印来电提示，记录当前模式，发送 `AT+MODE=2`（切通话模式），I2S 切到通话采样率 |
| HFP 挂断 | 发送 `AT+MODE=<之前模式>`（恢复来电前的模式），恢复之前的 I2S 配置 |

> **手动模式**：以上联动为默认行为。开发者可通过 `at log` 查看事件但不自动触发 AT 命令，后续可增加 `auto [on/off]` 命令切换自动/手动模式。

---

## 6. Kconfig 与 prj.conf 配置策略

### 6.1 去掉的功能（工装不需要）

| 配置 | 说明 |
|------|------|
| `CONFIG_ACOMP` | 语音唤醒算法 |
| `CONFIG_LS_CHAT` | 云端大模型 |
| `CONFIG_SERVER_VOICE_LSCHAT` | LSChat 服务 |
| `CONFIG_APP_NET_TYPE_WIFI` | WiFi 网络 |
| `CONFIG_LWIP` | TCP/IP 协议栈 |
| `CONFIG_SDK_MODULE_MBEDTLS` | TLS 加密 |
| `CONFIG_EBUS` | ebus 消息总线 |
| `CONFIG_CATEGORY_EBIKE` | sunra-e-bike 品类逻辑 |

### 6.2 新增/修改的配置

| 配置 | 值 | 说明 |
|------|-----|------|
| `CONFIG_BT_CLASSIC_ROLE_SOURCE` | n | 关闭 Source |
| `CONFIG_BT_CLASSIC_ROLE_SINK` | y | 开启 Sink |
| `CONFIG_LISA_BLUETOOTH_DEVICE_NAME` | `"ARCS_TESTER"` | 蓝牙设备名 |
| `CONFIG_LISA_I2S1` | y | I2S 接口 |
| `CONFIG_LISA_UART0` | y | Shell 串口 |
| `CONFIG_LISA_UART1` | y | 与 AI Module 通信的 Uart（921600 8N1，匹配 AT 协议规范） |
| `CONFIG_SDK_MODULE_CAT` | y | cAT 命令框架（与被测 AI Module 技术栈统一） |
| `CONFIG_TINY_USB` | y | USB 设备支持 |
| `CONFIG_ADB_SHELL` | y | ADB Shell（开发者通过 `adb shell` 操作工装） |
| `CONFIG_ADB_SYNC` | y | ADB 文件同步 |
| `CONFIG_FILE_SYSTEM` | y | 文件系统（ADB 依赖） |
| `CONFIG_DISK_DRIVER_FLASH` | y | Flash 磁盘驱动（ADB 依赖） |

### 6.3 保留的配置

| 配置 | 说明 |
|------|------|
| `CONFIG_LISA_BLUETOOTH_CLASSIC` | 经典蓝牙（角色改为 Sink） |
| `CONFIG_LISA_BLUETOOTH_CLASSIC_HFP` | HFP 通话支持 |
| `CONFIG_LISA_BLUETOOTH_CLASSIC_AUDIO` | 蓝牙音频框架 |
| `CONFIG_LISA_I2S_DEVICE` | I2S 设备驱动 |
| `CONFIG_LISA_UART_DEVICE` | UART 设备驱动 |
| `CONFIG_LISA_GPIO_DEVICE` | GPIO |
| `CONFIG_LISA_SHELL` | Shell 命令行 |
| `CONFIG_SDK_MODULE_LETTER_SHELL` | Shell 框架 |
| `CONFIG_TINY_USB` | USB 设备（ADB） |
| `CONFIG_LSFS` / `CONFIG_LSFS_FAT` | 文件系统（ADB 依赖） |
| `CONFIG_LISA_KV` | KV 存储（配对信息） |

---

## 7. 测试范围（优先级）

### P0 — 核心（首版实现）

| 模块 | 测试内容 |
|------|----------|
| **蓝牙 Sink** | 工装连接手机、A2DP 音频接收、HFP 通话 |
| **I2S 桥接** | BT→I2S TX 播音、I2S RX→BT 录音、采样率切换 |
| **AT 透传** | 原始 AT 命令发送/响应接收、URC 实时打印 |
| **AI Module 蓝牙管理** | btm 快捷命令操作 AI Module 连接蓝牙耳机（全链路必需） |
| **模式管理** | mode 快捷命令、来电自动切换通话模式 |
| **语音交互** | voice 快捷命令、对话状态 URC 显示 |
| **音频控制** | I2S 配置、音量控制、播放状态同步 |
| **全链路验证** | 手机→工装→AI Module→蓝牙耳机 端到端音频通路 |

### 全链路验证场景

| 场景 | 步骤 | 预期结果 |
|------|------|----------|
| **音乐全链路** | 1. `bt connect <手机>` 2. `btm connect <耳机>` 通过 AT 让 AI Module 连耳机 3. `mode music` 4. 手机播放音乐 | 蓝牙耳机听到手机音乐 |
| **通话全链路** | 1. 工装已连手机，AI Module 已连耳机 2. 手机来电 3. 工装自动切通话模式 | 耳机听到通话语音，耳机 MIC 语音传回手机 |
| **语音交互** | 1. `mode voice` 2. `voice init` 3. `voice start` | AI Module 通过耳机 MIC 采音→云端→TTS 从耳机播出 |

### P1 — 扩展（后续迭代）

| 模块 | 测试内容 |
|------|----------|
| **4G 网络** | AT 命令透传即可覆盖（`at send AT+NETEN=1` 等） |
| **OTA 升级** | AT 命令透传覆盖 |
| **auto 模式** | 自动/手动联动切换 |
| **音频回环测试** | `audio loopback` I2S 自检 |
