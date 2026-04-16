# sunra-e-bike 语音交互工程设计

## 概述

基于 ARCS 双核 CP+AP 架构，为新日二轮车项目创建语音交互工程。CP 端运行业务逻辑和 AT 命令处理，AP 端运行单麦语音算法。通过 UART AT 命令与仪表 SoC 和 MCU 通信。

## 架构

```
┌─────────────────────────────────────────────────────┐
│                    AP Core (remote-ap)               │
│   Luna NPU + 单麦算法 (ACOMP wakeup/wsp)            │
│   构建时传 CONFIG_BOARD_SINGLE_MIC=y, 不修改源码      │
└───────────────────────┬─────────────────────────────┘
                        │ IPC (ic_message / virtqueue)
┌───────────────────────┴─────────────────────────────┐
│                    CP Core (sunra-e-bike)             │
│                                                       │
│  ┌──────────┐  ┌──────────┐  ┌──────────┐           │
│  │ platform │──│  ebus    │──│ lschat   │           │
│  │  init    │  │ voice_msg│  │  cloud   │           │
│  └──────────┘  └────┬─────┘  └──────────┘           │
│                     │                                 │
│       ┌─────────────┴──────────────┐                 │
│       │      AT Command Layer       │                 │
│       │    (arcs-sdk/modules/cAT)   │                 │
│       │                             │                 │
│       │  ┌─────────┐ ┌───────────┐ │                 │
│       │  │ uart2   │ │  uart3    │ │                 │
│       │  │(仪表SoC)│ │  (MCU)    │ │                 │
│       │  └─────────┘ └───────────┘ │                 │
│       └─────────────────────────────┘                 │
└──────────────────────────────────────────────────────┘
```

## 目录结构

### CP 端 — `apps/sunra-e-bike/`

```
apps/sunra-e-bike/
├── CMakeLists.txt              # 构建定义 (基于 aopu-yuba 裁剪)
├── Kconfig                     # CATEGORY_EBIKE + cAT 模块
├── prj.conf                    # 单麦/WiFi/cAT/双 UART 配置
├── main.c                      # 入口: AT 服务初始化 + 看门狗
├── memap.h                     # 内存映射 (复用 aopu-yuba)
├── version / version.cmake / version.h.in
│
├── at_service/                 # AT 命令服务层
│   ├── CMakeLists.txt
│   ├── at_service.h            # 公共 API
│   ├── at_service.c            # 两路 cAT 实例 + UART adapter 初始化
│   ├── at_cmd_voice.c/.h       # 3.1 语音交互 (完整实现)
│   ├── at_cmd_net.c            # 3.2 4G 网络 (框架+stub)
│   ├── at_cmd_bt.c             # 3.3 蓝牙 (框架+stub)
│   ├── at_cmd_mode.c           # 3.4 模式管理 (框架+stub)
│   ├── at_cmd_audio.c          # 3.5 音频控制 (框架+stub)
│   └── at_cmd_ota.c            # 3.6 OTA 升级 (框架+stub)
│
├── tone/
│   └── tone.h                  # 提示音 ID 定义
│
└── docs/                       # 需求和协议文档 (已有)
```

### 品类目录 — `src/category/ebike/`

```
src/category/ebike/
├── CMakeLists.txt
├── Kconfig                     # CATEGORY_EBIKE 选项
├── pdk_player.c              # ebus 订阅: 播放器事件
└── voice_ebike_msg.c           # ebus: AT 层与平台服务桥接
```

### AP 端 — 复用 `apps/remote-ap/`

不修改源码，构建时传入单麦配置参数。

## AT 命令层设计

### cAT 实例管理

两路 UART 共享同一组命令定义，各自独立的 `cat_object` 和 `cat_uart_adapter_t`：

```c
// at_service.c
static struct cat_object cat_uart2;       // 仪表 SoC (全量命令)
static struct cat_object cat_uart3;       // MCU (不支持 AT+NETEN)

static cat_uart_adapter_t *adapter_uart2;
static cat_uart_adapter_t *adapter_uart3;
```

uart3 通过 `cat_command.disable` 字段禁用 `AT+NETEN` 命令。

### UART 配置

| 接口 | 波特率 | 数据位 | 校验 | 停止位 | 连接对象 |
|------|--------|--------|------|--------|----------|
| uart2 | 921600 | 8 | 无 | 1 | 仪表 SoC |
| uart3 | 921600 | 8 | 无 | 1 | MCU |

### cAT Command Group 划分

每个 AT 模块对应一个 `cat_command_group`：

| Group | 命令 | 状态 |
|-------|------|------|
| voice | VOICEINIT, VOICEERM, VOICEMODE, VOICESTART, VOICESTOP + URCs | 完整实现 |
| net | NETEN, NETSTATE, HTTPREQ, MQTTCONN/DISC/SUB/UNSUB/PUB + URCs | 框架+stub |
| bt | BTSCAN, BTCONN, BTDISCONN, BTINFO, BTDEL, BTAUTO, BTMIC + URCs | 框架+stub |
| mode | MODE + URCs | 框架+stub |
| audio | I2SCFG, VOLUME, AUDIODEV | 框架+stub |
| ota | OTAVER, OTACHECK, OTASTART, OTASTOP, OTAREBOOT + URCs | 框架+stub |

### 3.1 语音交互完整实现

#### 命令处理

| AT 命令 | cAT 类型 | 实现 |
|---------|---------|------|
| `AT+VOICEINIT=<user,vehicle>` | WRITE | 存储参数, 启动 LSChat 云端连接 |
| `AT+VOICEINIT?` | READ | 返回 voice_state, user_info, vehicle |
| `AT+VOICEERM` | RUN | 断开云端, 停止语音服务 |
| `AT+VOICEMODE=<mode>` | WRITE | 设置单次/连续对话模式 |
| `AT+VOICEMODE?` | READ | 返回当前模式 |
| `AT+VOICESTART` | RUN | 发布 PDK_MSG_WAKEUP_BUTTON_START |
| `AT+VOICESTART?` | READ | 返回当前对话状态 |
| `AT+VOICESTOP` | RUN | 强制结束当前对话 |

#### URC 上报

| URC | ebus 触发事件 | 数据 |
|-----|--------------|------|
| `+VOICESTATE:<state>` | 对话状态变化 | 0=空闲,1=识别,2=思考,3=回复 |
| `+VOICEASR:<state>,<text>` | ASR 文本 | state(0/1) + 识别文本 |
| `+VOICENLP:<data>` | NLP 帧数据 | 云端 NLP 数据 |
| `+VOICEFINISH` | 对话结束 | 无参数 |

URC 通过 `cat_trigger_unsolicited_read()` 推送，两路 UART 同时上报。

### ebus ↔ AT 桥接

```
主机 AT 命令 → cAT handler → pdk_msg_pub() → ebus 内部分发
ebus 事件 → pdk_msg_sub() callback → cat_trigger_unsolicited_read() → URC 上报
```

## 配置 (prj.conf 关键项)

```kconfig
CONFIG_ARCS_CP_CORE=y
CONFIG_CATEGORY_EBIKE=y

# cAT
CONFIG_SDK_MODULE_CAT=y
CONFIG_SDK_MODULE_CAT_UNSOLICITED_BUFFER_SIZE=8

# 单麦
CONFIG_ACOMP_WAKEUP=y
CONFIG_ACOMP_WAKEUP_ALGORITHM_TYPE_SINGLE_MIC=y

# UART
CONFIG_LISA_UART2=y
CONFIG_LISA_UART3=y

# IPC
CONFIG_ARCS_HAL_IPC=y
CONFIG_ARCS_HAL_IPC_FLASH_AGENT=y

# 云端
CONFIG_LS_CHAT=y

# WiFi
CONFIG_LWIP=y
CONFIG_WIFI=y

# 音频
CONFIG_LITE_ADC=y
CONFIG_LITE_DAC=y
CONFIG_SDK_MODULE_LISA_PLAYER=y
```

## 从 aopu-yuba 裁剪清单

**移除**:
- `recognize/` — 家电控制/雷达/气味传感器
- `msgs/recognize_cmd_msg.c` — 离线命令消息处理
- MCP tools — 本项目通过 AT 与主机交互
- 显示/摄像头/触摸配置

**新增**:
- `at_service/` — cAT AT 命令服务
- `src/category/ebike/` — 二轮车品类
