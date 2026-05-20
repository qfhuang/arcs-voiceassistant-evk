# ARCS PDK - 产品解决方案软件开发包

ARCS PDK（Product Software Development Kit）是基于 ARCS SDK 构建的产品级应用开发框架。面向 RISC-V 嵌入式平台，为智能语音、智能出行、智能学习等场景提供从硬件抽象到业务逻辑的完整解决方案，帮助开发者快速构建和交付产品固件。

## 定位

ARCS PDK 处于 ARCS SDK 之上、最终产品固件之下：

```
┌─────────────────────────────────────────┐
│            产品固件 (apps/)              │  ← 面向具体产品的定制开发
├─────────────────────────────────────────┤
│         ARCS PDK (src/ + modules/)      │  ← 通用框架、中间件、品类适配
├─────────────────────────────────────────┤
│          ARCS SDK (arcs-sdk/)           │  ← HAL、驱动、操作系统、公共模块
├─────────────────────────────────────────┤
│          RISC-V 硬件 (Nuclei)           │
└─────────────────────────────────────────┘
```

- **ARCS SDK**：提供底层 HAL、驱动和 RTOS，是硬件抽象层
- **ARCS PDK**：在 SDK 之上封装通用业务框架、中间件和品类适配，降低产品开发门槛
- **apps/**：基于 PDK 进行产品定制开发，每个 app 对应一个具体产品方案


## 双核架构

支持 CP + AP 双核运行模式（也支持 CP 单核模式）：

- **CP（业务处理器）**：运行业务固件，包括 UI、按键、驱动、网络等业务逻辑
- **AP（算法处理器）**：运行算法模块（语音、图像等）
- **IPC**：CP 与 AP 通过 IPC 机制通信


## 工程结构

```
voiceassistant/              # 项目根目录
├── apps/                    # 产品方案工程，应用层代码，定制方案开发目录
├── src/                     # PDK 核心代码（消息框架、品类适配、中间件、系统服务）
├── modules/                 # 独立模块（事件总线、大模型 SDK、UI 组件库）
├── arcs-sdk/                # ARCS SDK（子模块）
├── tools/                   # 开发辅助工具（资源处理、烧录、调试等）
├── script/                  # 编译相关脚本（如分区表生成工具 partition_gen、整包打包工具 bin_packer）
├── docs/                    # 项目文档
└── build.sh                 # 工程构建脚本
```

## 快速开始

> **⚠️ 特别注意：** 本仓库使用了 Git LFS（Large File Storage）管理大文件。请在克隆仓库前务必先安装 git-lfs，否则拉取到的大文件将只是指针文件而非实际内容。
>
> ```bash
> # 安装 git-lfs（以 Ubuntu 为例）
> sudo apt install git-lfs
>
> # 初始化 git-lfs
> git lfs install
>
> # 然后再克隆仓库
> git clone <repo-url>
> ```

### 环境搭建

参考 SDK 开发文档：[ARCS SDK 在线文档](https://docs2.listenai.com/arcs-sdk/latest/zh/html/index.html)

### 构建 & 烧录

参考对应app目录下的说明文档
