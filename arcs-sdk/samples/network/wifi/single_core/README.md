# WiFi 单核运行示例

## 功能说明

此示例演示如何在单核模式下运行完整的 WiFi 功能，也可作为客户板 WiFi/RF 排查测试固件。

在单核 WiFi 架构中，WiFi 协议栈和 LWIP 网络栈运行在同一个核心上。

### 核心组件

本示例主要涉及两个关键组件：

#### 1. MAC Manager（MAC 地址管理）

负责管理和提供 WiFi MAC 地址：
- 从芯片 ID 生成 MAC 地址
- 或从 Flash/OTP 读取预设的 MAC 地址
- 通过 `custom_mac` 回调提供给 WiFi 底层使用

#### 2. WiFi Manager（WiFi 连接管理）

负责管理 WiFi 连接的生命周期：
- 扫描和连接 AP
- 自动重连机制
- 连接状态管理
- AP 配置的持久化存储

## 硬件连接

本示例使用芯片内部 WiFi 外设，无需额外接线。

**串口输出：**
- 串口 TX: PA21
- 波特率：921600

## 示例内容

1. 初始化 Shell
2. 初始化 MAC Manager
3. 配置 WiFi 回调并初始化 WiFi
4. 初始化文件系统和 KV 存储
5. 配置 WiFi Manager 并等待通过 Shell 手动测试

## 编译

```{eval-rst}
.. include:: /sample_build.rst
```

## 烧录

```{eval-rst}
.. include:: /sample_flash.rst
```

## 预期输出

系统启动后，终端将输出 WiFi 初始化日志：

```
[INFO] app-wifi: custom_get_wifi_mac: 0, XX:XX:XX:XX:XX:XX
[INFO] app-wifi: WiFi test firmware ready, no default auto-connect
```

## 核心代码

### 1. MAC Manager 初始化

初始化 MAC 地址管理器，用于提供 WiFi MAC 地址：

```c
static void user_mac_manager_init(void)
{
    mac_manager_config_t config = {
        .random_mac_if_mac_invalid = false,
    };

    m_mac_manager = mac_manager_init(
        mac_manager_ops_get()->mem_ops, 
        mac_manager_ops_get()->content_ops, 
        &config
    );
}
```

### 2. 自定义 WiFi MAC 地址

通过 MAC Manager 获取 MAC 地址，并提供给 WiFi 使用：

```c
static int8_t custom_get_wifi_mac(uint8_t mac_addr[6])
{
    int8_t ret = 0;

    if (!mac_addr)
        return -1;

    ret = mac_manager_get(m_mac_manager, mac_addr, 6);
    LOGI("custom_get_wifi_mac: %d, %02X:%02X:%02X:%02X:%02X:%02X", 
         ret, mac_addr[0], mac_addr[1], mac_addr[2], 
         mac_addr[3], mac_addr[4], mac_addr[5]);
    return ret;
}
```

### 3. WiFi Manager 配置

配置 WiFi Manager，启用 STA 模式并注册连接回调：

```c
static void user_wifi_manager_init(void)
{
    wifi_mgr_init(wifi_mgr_ops_get());
    wifi_mgr_sta_enable();
    wifi_mgr_sta_add_connection_cb(wifi_mgr_connection_cb, NULL);

    /* 清除旧的 AP 配置，避免上电自动连历史热点 */
    int count = wifi_mgr_storage_search_ap(list, 10, SEARCH_ALL, NULL);
    for (int i = 0; i < count; i++) {
        LOGI("Deleting saved AP: ssid=%s", list[i].ssid);
        wifi_mgr_storage_delete_ap(&list[i]);
    }
}
```

### 4. 主函数

```c
int main(int argc, char **argv)
{
    int ret = 0;

    // 1. 初始化 Shell
    ret = lisa_shell_init();
    if (ret != 0) {
        LOGI("Failed to initialize shell (error: %d)\n", ret);
    }

    // 2. 初始化 MAC Manager
    user_mac_manager_init();

    // 3. 配置 WiFi 回调并初始化
    lisa_wifi_ops_t ops = {
        .custom_mac = custom_get_wifi_mac,
    };
    lisa_wifi_init(&ops);

    // 4. 初始化文件系统、KV 存储和 WiFi Manager
    user_fs_init();
    lisa_kv_init();
    user_wifi_manager_init();

    while (1) {
        vTaskDelay(pdMS_TO_TICKS(1000));
    }

    return 0;
}
```

## Shell 命令

本示例提供了 `wifi` Shell 命令用于调试和控制：

```bash
# 查看测试命令帮助
wifi

# 统计指定热点 RSSI
wifi scan_stat A909 10

# 对指定热点重复连接测试
wifi connect_test A909 A188888888 10

# 底层 WiFi 调试命令
wifi wifi?
wifi wifi_scan
wifi wifi_connect -s A909 -k A188888888
wifi wifi_link_status
wifi wifi_rssi

# 其他 WiFi 相关命令请参考 Shell 输出
```

## 相关文档

- [LISA WiFi 组件文档](../../../../components/lisa_wifi/README.md) - 了解 WiFi 初始化的详细说明
- [MAC Manager 文档](../../../../modules/mac_manager/README.md) - MAC 地址管理组件
- [WiFi Manager 文档](../../../../modules/wifi_manager/README.md) - WiFi 连接管理组件

## 注意事项

1. **默认行为**：测试固件上电后不会自动连接固定热点，适合客户现场手动测试
2. **RSSI 对比**：建议开发板和客户板在同一热点、同一距离、同一朝向下执行 `wifi scan_stat <ssid> <count>` 对比平均 RSSI
3. **连接成功率**：建议执行 `wifi connect_test <ssid> <pwd> <count>` 统计重复连接成功率
4. **同步初始化**：单核模式下 WiFi 初始化是同步的，可以在 `lisa_wifi_init()` 返回后直接初始化依赖模块
