# 模块划分

## 应用层 (apps/)

```
apps/arcs-evb/
├── main.c                   # 应用入口
├── voice_player.c           # 语音播放控制
├── prj.conf                 # Kconfig 配置
├── CMakeLists.txt           # 构建配置
├── services/                # 应用服务
│   ├── service_led.c        # LED 控制
│   ├── service_button.c     # 按键管理
│   ├── service_volume.c     # 音量管理
│   ├── service_brightness.c # 亮度管理
│   ├── service_camera.c     # 摄像头
│   └── service_alarm.c      # 闹钟
├── romfs/                   # ROMFS 资源
│   └── image/
│       ├── zh-CN/
│       │   ├── algo.bin     # 唤醒算法模型
│       │   ├── wrap.json    # 算法参数
│       │   ├── tone.bin     # 提示音
│       │   └── config.ini   # 配置文件
│       └── en-GB/           # 英文资源
└── tone/                    # 提示音定义
```

## 产品分类层 (src/category/)

支持多产品线共存，通过条件编译选择：

```
src/category/
├── comm/                    # 通用模块（始终编译）
│   ├── app_datas.c/h       # 应用数据管理
│   └── msgs/               # 消息处理器
│       ├── voice_cloud_msg.c
│       ├── voice_wakeup_msg.c
│       ├── voice_wifi_msg.c
│       ├── voice_rcmd_msg.c
│       └── voice_platform.c
├── evb/                     # EVB 评估板
├── yuba/                    # YUBA 产品
└── robot/                   # 机器人产品
```

**CMake 条件编译**：
```cmake
add_subdirectory(comm)

if (CONFIG_CATEGORY_YUBA)
    add_subdirectory(yuba)
elseif (CONFIG_CATEGORY_EVB)
    add_subdirectory(evb)
elseif (CONFIG_CATEGORY_ROBOT)
    add_subdirectory(robot)
endif()
```

## 中间件层 (src/middleware/)

26+ 个独立模块，提供硬件抽象和通用功能：

| 类别 | 模块 | 功能 |
|------|------|------|
| **硬件驱动** | audio/ | 音频处理 |
| | display/ | 显示驱动 |
| | led/ | LED 控制 |
| | button/ | 按键管理 |
| | battery/ | 电池管理 |
| | usb/ | USB 接口 |
| **通信协议** | wifi/ | WiFi 管理 |
| | ble/ | 蓝牙低功耗 |
| **存储管理** | kv/ | 键值存储 |
| | flash/ | Flash 管理 |
| | fs/ | 文件系统 |
| | romfs/ | 只读文件系统 |
| **功能组件** | player/ | 播放器管理 |
| | alarm/ | 闹钟功能 |
| | power/ | 电源管理 |
| | tone/ | 提示音 |
| | rcmd_router/ | 远程命令路由 |
| | workqueue/ | 工作队列 |

## 全局配置 (app_datas)

`app_datas` 结构体管理应用的全局状态和配置：

```c
struct app_datas {
    // 云端凭证
    char pid[64];                    // 产品 ID
    char sid[64];                    // 产品密钥
    char did[64];                    // 设备 ID

    // 连接状态
    uint8_t wifi_connected;          // WiFi 连接状态
    uint8_t network_connected;       // 网络连接状态
    uint8_t voice_cloud_connected;   // 云端连接状态

    // 功能配置
    uint8_t full_duplex;             // 全双工模式
    uint32_t full_duplex_timeout_ms; // 全双工超时
    uint8_t can_wakeup;              // 是否可唤醒
    uint8_t voice_work_mode;         // 工作模式
    uint8_t oneshot;                 // 单次模式

    // 云端 URL
    char host[128];                  // WebSocket 主机
    char token_url[128];             // 认证 URL
    // ...
};

// 获取全局配置
struct app_datas *get_app_datas(void);
```

**工作模式标志**：
```c
#define VOICE_WORK_MODE_VOICE_WAKEUP  (1 << 0)  // 语音唤醒
#define VOICE_WORK_MODE_BUTTON_WAKEUP (1 << 1)  // 按键唤醒
```

## SDK 层 (arcs-sdk/)

SDK 提供底层支持：

```
arcs-sdk/
├── components/              # SDK 组件（33+）
│   ├── lisa_wifi/          # WiFi
│   ├── lisa_bluetooth/     # 蓝牙
│   ├── lisa_kv/            # 键值存储
│   ├── lisa_log/           # 日志
│   ├── lisa_shell/         # Shell
│   └── ...
├── drivers/                 # 设备驱动（18+）
│   ├── lisa_uart/
│   ├── lisa_gpio/
│   ├── lisa_spi/
│   ├── lisa_i2c/
│   ├── lisa_audio/
│   └── ...
├── modules/                 # 第三方库（70+）
│   ├── freertos/
│   ├── mbedtls/
│   ├── lvgl/
│   ├── cjson/
│   └── ...
└── startup/                 # 启动代码
```
