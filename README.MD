# ARCS PDK - 产品解决方案软件开发包

基于 ARCS SDK 的产品解决方案软件开发包（Product Software Development Kit），支持多种嵌入式智能设备应用的快速开发。

## 项目概述

ARCS PDK 是一个完整的嵌入式应用开发框架，提供了从底层硬件抽象到上层业务逻辑的完整解决方案。基于 RISC-V 架构（Nuclei），支持单核和双核（CP+AP）运行模式。

### 支持的应用场景

- **语音交互设备**：智能音箱、语音助手（arcs-evb, aopu-yuba）
- **智能出行设备**：电动车语音交互系统（sunra-e-bike）
- **智能办公设备**：扫描笔（scanpen）
- **音频设备**：音频播放录制设备（audio-play-rec）
- **自定义应用**：基于框架快速开发新产品

### 核心特性

- **通用消息框架**：基于 ebus 的发布/订阅消息系统
- **模块化架构**：26+ 中间件模块，按需集成
- **多核支持**：CP（通信处理器）+ AP（应用处理器）双核架构
- **丰富的连接性**：WiFi、BLE、BT Classic、USB
- **云端服务**：LSChat 大模型集成（可选）
- **完整工具链**：构建、烧录、调试一体化

## 环境搭建

参考 SDK 开发文档：
- [ARCS SDK 在线文档](https://docs2.listenai.com/arcs-sdk/v0.1.0/zh/html/get_started.html)

## 工程结构

### 顶层目录

```
voiceassistant/          # 项目根目录（历史命名，实际为 ARCS PDK）
├── apps/                # 应用方案工程集合
├── arcs-sdk/            # ARCS SDK 核心框架（子模块）
├── modules/             # 项目级第三方模块
├── res/                 # 资源文件（固件、配置、音频、图片等）
├── src/                 # PDK 核心代码（通用框架和中间件）
├── tools/               # 开发工具和脚本
├── docs/                # 项目文档
└── build.sh             # 工程构建脚本
```

### 应用列表

| 应用 | 目录 | 说明 |
|------|------|------|
| arcs-evb | `apps/arcs-evb` | 语音助手 EVB 方案（单核） |
| aopu-yuba | `apps/aopu-yuba` | 语音助手 YUBA 方案（双核 CP+AP） |
| sunra-e-bike | `apps/sunra-e-bike` | 电动车语音交互方案（双核 CP+AP） |
| scanpen | `apps/scanpen` | 扫描笔应用 |
| audio-play-rec | `apps/audio-play-rec` | 音频播放录制测试应用 |
| remote-ap | `apps/remote-ap` | AP 核独立应用（配合双核方案） |
| helloworld | `apps/helloworld` | 最小示例应用 |

详细说明请参考各应用目录下的 README 文件。

### PDK 核心代码 (src/)

```
src/
├── framework/           # PDK 消息框架
│   ├── pdk_msg.h        # 消息框架 API（通用，适用于所有应用）
│   └── pdk_msg.c        # 消息框架实现
├── category/            # 品类适配层
│   ├── comm/            # 品类通用代码
│   ├── evb/             # EVB 品类实现
│   ├── yuba/            # YUBA 品类实现
│   ├── ebike/           # 电动车品类实现
│   └── scanpen/         # 扫描笔品类实现
├── middleware/          # 中间件层（26+ 模块）
│   ├── audio/           # 音频采集与处理
│   ├── player/          # 播放器
│   ├── bt_manager/      # 蓝牙管理
│   ├── button/          # 按键
│   ├── config/          # 配置管理
│   ├── display/         # 显示
│   ├── flash/           # Flash 存储
│   ├── fs/              # 文件系统
│   ├── kv/              # 键值存储
│   ├── led/             # LED 控制
│   ├── power/           # 电源管理
│   └── ...              # 更多中间件模块
├── server/              # 应用服务
│   └── lschat_server/   # LSChat 大模型云端服务（可选）
├── shell/cmd/           # Shell 调试命令
├── system/              # 系统服务
│   ├── platform.c       # 平台抽象层
│   ├── sys_wifi.c       # WiFi 系统服务
│   └── remote_logger.*  # 远程日志
└── utils/               # 工具库
```

**核心模块说明：**

- **framework/pdk_msg**：PDK 通用消息框架
  - 基于 ebus 的发布/订阅机制
  - 支持同步和异步消息传递
  - 适用于所有类型的应用
- **category**：品类适配层，封装不同产品形态的差异
- **middleware**：硬件抽象和系统服务，供应用层调用
- **server**：应用服务层（如 LSChat 云端服务）
- **shell**：调试命令行接口
- **system**：系统级服务（平台抽象、网络、日志等）
- **utils**：通用工具库

## 核心架构

### 消息框架（Message Framework）

PDK 的核心是基于 ebus 的消息框架，提供了应用层的发布/订阅机制：

```c
// 订阅消息
pdk_msg_sub(PDK_MSG_WIFI_CONNECTED, on_wifi_connected, user_data);

// 发布消息
pdk_msg_pub(PDK_MSG_WIFI_CONNECTED, data, len);

// 消息 ID 由 domain + event 组成
PDK_MSG_ID(domain, evt)  // (domain << 16) | evt
```

**消息域（Message Domains）**：
- SYSTEM - 系统事件
- WIFI/BLE - 网络连接
- BUTTON - 按键输入
- WAKEUP - 唤醒事件（语音应用）
- CLOUD - 云端服务（语音应用）
- PLAYER - 播放器
- ALARM - 闹钟（语音应用）
- 等等...

### 双核架构（可选）

支持 CP（通信处理器）+ AP（应用处理器）双核模式：

- **CP 核**：运行算法、网络通信、业务逻辑
- **AP 核**：运行音频组件、UI 等
- **IPC 通信**：CP 和 AP 通过 IPC 机制通信

单核应用（如 arcs-evb）在 CP 核上运行全部功能。

