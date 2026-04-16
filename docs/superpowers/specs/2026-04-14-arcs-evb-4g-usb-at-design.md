# arcs-evb 4G USB AT 网络支持设计

## 概述

为 `apps/arcs-evb` 增加 WiFi / 4G 网络二选一配置。4G 模式使用 EC801E 模块，通过 CherryUSB Host CDC 虚拟串口（USB AT）接入 LISA_MODEM，参考 `arcs-sdk/samples/network/modem/prj_usb_at.conf`。

## 约束

- 4G 模式下 USB 切换为 Host 模式，USB Device 功能（CDC ACM 串口、MSC U盘）不可用
- 不涉及 LLM 模型下载逻辑的修改
- 编译时选择，不支持运行时切换

## 修改文件

### 1. `apps/arcs-evb/Kconfig.net`

修改 `APP_NET_TYPE_4G` 选项：

```kconfig
config APP_NET_TYPE_4G
    bool "4G Modem (EC801E USB AT)"
    select LISA_MODEM
    select LISA_MODEM_DRIVER_EC801E
    select CHERRYUSB
    select CHERRYUSB_HOST
    select CHERRYUSB_HOST_MUSB_LISA
    select CHERRYUSB_HOST_CDC_ECM
    select CHERRYUSB_HOST_GSM
    help
      Use EC801E 4G module via USB CDC virtual serial (AT commands).
      USB switches to Host mode; Device functions (ACM/MSC) are unavailable.
```

4G 模式块增加：
- `CHERRYUSB_HOST_CDC_ECM_NETIF` default n（ECM 接口仅用于枚举，不绑定 lwIP）
- `CHERRYUSB_DEVICE` default n（禁用 USB Device）
- `CHERRYUSB_DEVICE_MUSB_LISA` default n
- `CHERRYUSB_DEVICE_CDC_ACM` default n
- `CHERRYUSB_DEVICE_MSC` default n
- `LISA_MODEM_DRIVER_EC801E` default y
- `SAL_USING_POSIX` default y
- `LISA_NET` default y

WiFi 模式块增加 USB Device 相关 select（保持现有 USB Device 功能）：
- select CHERRYUSB
- select CHERRYUSB_DEVICE
- select CHERRYUSB_DEVICE_MUSB_LISA
- select CHERRYUSB_DEVICE_CDC_ACM
- select CHERRYUSB_DEVICE_MSC

### 2. `apps/arcs-evb/prj.conf`

- 移除硬编码的 `CONFIG_CHERRYUSB_DEVICE*` 配置（由 Kconfig.net WiFi 模式自动 select）
- 移除硬编码的 WiFi 相关配置（`CONFIG_WIFI=y`, `CONFIG_WIFI_MANAGER=y`, `CONFIG_LISA_WIFI=y`, `CONFIG_WIFI_LWIP_SAME_CORE=y`）— 已在当前 diff 中完成
- 底部保留 `CONFIG_APP_NET_TYPE_4G=y`（或 `CONFIG_APP_NET_TYPE_WIFI=y` 切换）

### 3. `src/system/platform.c`

在 `#if CONFIG_LISA_MODEM` 块中，根据 `CONFIG_CHERRYUSB_HOST` 区分初始化路径：

```c
#if CONFIG_LISA_MODEM
#if CONFIG_CHERRYUSB_HOST
    // USB AT 模式：初始化 USB Host，扫描 EC801E，创建 USB serial transport
    extern bool lisa_modem_usb_at_init(void);
    if (lisa_modem_usb_at_init()) {
        pdk_msg_pub(PDK_MSG_SYSTEM_NETWORK_IP_READY, NULL, 0);
    }
#else
    // UART 模式
    if (lisa_modem_module_init(AT_4G_UART_DEVICE)) {
        pdk_msg_pub(PDK_MSG_SYSTEM_NETWORK_IP_READY, NULL, 0);
    }
#endif
#endif
```

### 4. 新增 `src/system/modem_usb_at_init.c`

参考 `arcs-sdk/samples/network/modem/src/modem_backend_usb_at.c`，实现 `lisa_modem_usb_at_init()`：

- `SYS_INIT` 注册 USB Host 硬件初始化（USB PHY 时钟、ID 引脚配置）
- `usbh_initialize()` 初始化 USB Host 控制器
- 轮询扫描 `/dev/ttyUSB0-3`，匹配 EC801E VID:PID (0x2c7c:0x0903) 的 AT 接口（interface 3）
- 通过 `at_transport_usbh_serial_create()` 创建 transport
- 通过 `lisa_modem_create_with_transport()` 创建 modem 并注册为默认 modem
- 注册 netdev

### 5. 构建系统

`src/system/CMakeLists.txt`（或对应构建文件）中条件编译 `modem_usb_at_init.c`：
- 仅在 `CONFIG_LISA_MODEM && CONFIG_CHERRYUSB_HOST` 时编译
