# ARCS-EVB 开发文档

ARCS-EVB 是一个基于 ARCS 芯片的智能语音交互解决方案，支持语音唤醒、语音识别、云端对话、TTS 语音合成等功能。

## 主要功能

- **语音唤醒**: 支持本地唤醒词识别（如 "小奥同学"、"你好小奥"）
- **按键唤醒**: 支持 PTT（Push-To-Talk）按键触发
- **云端对话**: 基于 WebSocket 的云端语音交互
- **TTS 播放**: 云端 TTS 音频流播放
- **显示界面**: 基于 LVGL 8 的图形界面
- **多种连接**: WiFi 和 BLE 配网

## 文档目录

| 文档 | 说明 |
|------|------|
| [系统架构](./01-architecture.md) | 分层架构、多核设计、启动流程 |
| [消息系统](./02-message-system.md) | 发布/订阅机制、消息类型、流转示例 |
| [模块划分](./03-modules.md) | 应用层、中间件层、SDK 层组织 |
| [工程构建](./04-build.md) | 构建命令、Kconfig 配置 |
| [开发指南](./05-development-guide.md) | 添加模块、调试技巧、常见问题 |
| [资源文件](./06-resources.md) | tone.bin、algo.bin、ROMFS |
| [云端协议](./07-cloud-protocol.md) | WebSocket 认证、消息格式、音频传输 |
| [BLE 配网](./08-ble-provisioning.md) | GATT 服务、配网协议、流程 |
| [内存布局](./09-memory-layout.md) | Flash 分区、RAM 分配、KV 存储 |

## 目录结构

```
arcs-evb/
├── apps/                    # 应用工程
│   ├── arcs-evb/           # 主应用（CP 核）
│   ├── arcs-mini/          # 小型应用（带 UI）
│   ├── aopu-yuba/          # YUBA 产品方案
│   └── remote-ap/          # AP 核应用
├── apps-ui/                 # UI 应用框架（LVGL）
├── arcs-sdk/               # ARCS SDK 核心框架（子模块）
├── boards/                  # 板级支持包
├── modules/                 # 项目级第三方模块
│   ├── ebus/               # 事件总线
│   ├── lschat/             # 云端通信
│   └── lisaui/             # UI 库
├── res/                     # 资源文件（固件、配置、音频）
├── src/                     # 核心源代码
│   ├── category/           # 产品分类模块
│   ├── framework/          # 消息框架
│   ├── middleware/         # 中间件层
│   ├── server/             # 服务器功能
│   ├── shell/              # 调试命令行
│   ├── system/             # 系统服务
│   └── utils/              # 工具库
├── tools/                   # 开发工具
├── build.sh                 # 主构建脚本
└── README.MD               # 项目说明
```

## 快速开始

```bash
# 构建
./build.sh -S ./apps/arcs-evb

# 清理并重新构建
./build.sh -S ./apps/arcs-evb -C

# 运行 menuconfig
./build.sh -S ./apps/arcs-evb -t menuconfig
```

## 关键文件索引

| 文件 | 用途 |
|------|------|
| `apps/arcs-evb/main.c` | 应用入口 |
| `apps/arcs-evb/prj.conf` | 应用配置 |
| `src/framework/voice_msg.h` | 消息定义 |
| `src/category/comm/app_datas.h` | 全局配置 |
| `arcs-sdk/startup/arcs/sys_init.h` | SYS_INIT 框架 |
| `build.sh` | 构建脚本 |
