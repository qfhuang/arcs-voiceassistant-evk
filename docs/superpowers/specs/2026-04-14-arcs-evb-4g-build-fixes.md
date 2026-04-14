# arcs-evb 4G USB 网络支持 — 编译修复记录

日期: 2026-04-14
分支: `feat/support_usb_net`
提交: `61b0b7a2`

## 背景

arcs-evb 应用新增 4G/WiFi 网络二选一支持。4G 模式使用 EC801E 模块通过 USB Host (CDC ECM + GSM AT) 联网，WiFi 模式保持原有 USB Device (CDC ACM + MSC) 功能。

切换方式：修改 `apps/arcs-evb/prj.conf` 中的一行配置：
```
# WiFi 模式
CONFIG_APP_NET_TYPE_WIFI=y

# 4G 模式
CONFIG_APP_NET_TYPE_4G=y
```

## 编译错误修复过程

### 错误 1: PBUF_POOL_BUFSIZE 未定义

**现象:**
```
arcs-sdk/modules/chryusb/platform/lwip/usbh_lwip.c:26:
#error PBUF_POOL_BUFSIZE must be larger than 1600
```

**原因:** USB CDC ECM 网络栈要求 `PBUF_POOL_BUFSIZE >= 1600`，但 lwIP 主配置头未定义此值。

**修复:** 在 `arcs-sdk/soc/arcs/hal/chip/arcs/include/net/lwipopts.h` 添加：
```c
#define PBUF_POOL_BUFSIZE  1600
```

> 注意：此修改在 arcs-sdk 嵌套子模块 (soc/arcs/hal) 中，尚未提交到子模块。

---

### 错误 2: USB Host Controller 函数未定义

**现象:**
```
undefined reference to `usbh_kill_urb'
undefined reference to `usbh_submit_urb'
```

**原因:** Kconfig choice `CHERRYUSB_HOST_IP` 默认选中 `CHERRYUSB_HOST_CUSTOM`，即使 `Kconfig.net` 中 `select CHERRYUSB_HOST_MUSB_LISA`，choice 默认值未被覆盖，导致 MUSB 驱动未编译。

**排查:** 检查 `build/generated/include/autoconf.h` 确认 `CONFIG_CHERRYUSB_HOST_CUSTOM=1`。

**修复:** 在 `apps/arcs-evb/prj.conf` 显式添加：
```
CONFIG_CHERRYUSB_HOST_MUSB_LISA=y
```

---

### 错误 3: WiFi Model 函数未定义

**现象:**
```
undefined reference to `model_wifi_init'
undefined reference to `model_wifi_scan_start'
undefined reference to `model_wifi_connect'
undefined reference to `model_wifi_get_connected_info'
...
```

**原因:** 4G 模式下 `CONFIG_WIFI_MANAGER` 未启用，`model_wifi.c` 不编译（已有条件编译），但 `setting_wifi_presenter.c` 仍无条件编译并调用了这些函数。

**修复:** `apps-ui/apps/llm/presenters/CMakeLists.txt` 中将 `setting_wifi_presenter.c` 包裹在条件编译中：
```cmake
if (CONFIG_WIFI_MANAGER)
    target_sources(${LISA_UI_LIB_NAME} PRIVATE setting_wifi_presenter.c)
endif()
```

---

### 错误 4: 更多 WiFi/USB Device 未定义引用

**现象:**
```
undefined reference to `model_wifi_init'          (lisa_ui_app.c, home_presenter.c)
undefined reference to `model_wifi_get_status'    (model_qrcode.c, home_presenter.c)
undefined reference to `setting_wifi_nav_scr'     (lisa_ui_app.c)
undefined reference to `user_usb_start'           (platform.c)
undefined reference to `app_usb_msc_enabled'      (platform.c)
undefined reference to `app_usb_cdc_audio_write'  (app_wakeup_debug.c)
```

**原因:** 多处代码无条件引用 WiFi model 和 USB Device 函数，4G 模式下这些模块不编译。

**修复汇总:**

| 文件 | 修改 |
|------|------|
| `apps-ui/apps/llm/lisa_ui_app.c` | `#ifdef CONFIG_WIFI_MANAGER` 包裹 model_wifi 头文件、init 调用、nav_scr 注册 |
| `apps-ui/apps/llm/models/model_qrcode.c` | `#ifdef CONFIG_WIFI_MANAGER` 包裹 wifi 状态检查，4G 模式走默认分支 |
| `apps-ui/apps/llm/presenters/home_presenter.c` | `#ifdef CONFIG_WIFI_MANAGER` 包裹 wifi 头文件、status 回调、init 调用 |
| `src/system/platform.c` | `#ifdef CONFIG_CHERRYUSB_DEVICE` 包裹 user_usb_start 和 app_usb_msc_enabled |
| `src/server/lschat_server/wakeup/app_wakeup_debug.c` | `#ifdef CONFIG_CHERRYUSB_DEVICE` 包裹 app_usb_cdc_audio_write |

---

## 未解决问题: SRAM 溢出

```
region `SRAM' overflowed by 69712 bytes

Memory region         Used Size  Region Size  %age Used
         PSRAM:     4738720 B         5 MB     90.38%
         FLASH:     3905196 B         8 MB     46.55%
          SRAM:      219216 B       146 KB    146.63%   ← 溢出
```

SRAM 超出 69712 字节。USB Host 栈 (CherryUSB MUSB + CDC ECM + lwIP netif) 引入了大量 BSS 段数据。

**可能的解决方向:**
1. 将 USB Host 相关大缓冲区标记为 `__psram_bss__` 放到 PSRAM
2. 减小 `CONFIG_HEAP_SIZE`（当前 0x5200 = 20KB）
3. 检查 CherryUSB 内部是否有可配置的缓冲区大小
4. 排查 `.symb` 文件中 BSS 段最大的符号，定向优化

## 修改文件清单

```
apps-ui/apps/llm/lisa_ui_app.c              # WiFi 条件编译
apps-ui/apps/llm/models/CMakeLists.txt      # model_wifi.c 条件编译
apps-ui/apps/llm/models/model_qrcode.c      # WiFi 状态检查条件编译
apps-ui/apps/llm/presenters/CMakeLists.txt  # setting_wifi_presenter.c 条件编译
apps-ui/apps/llm/presenters/home_presenter.c # WiFi 状态/init 条件编译
apps/arcs-evb/Kconfig.net                   # [新增] 网络类型选择
apps/arcs-evb/prj.conf                      # 4G 配置 + MUSB_LISA 显式选择
src/middleware/usb/CMakeLists.txt            # USB Device 条件编译
src/middleware/usb/usb_config.h              # USB Host 配置
src/system/CMakeLists.txt                   # modem_usb_at_init 编译
src/system/modem_usb_at_init.c              # [新增] USB AT 命令初始化
src/system/platform.c                       # USB Device 函数条件编译
src/server/lschat_server/wakeup/app_wakeup_debug.c # CDC audio 条件编译
arcs-sdk/soc/arcs/hal/.../lwipopts.h       # [子模块] PBUF_POOL_BUFSIZE
