#include "FreeRTOS.h"
#include "task.h"
#include "project_version.h"

#define TAG "main"

#include "lisa_log.h"
#include "alarm_aiui.h"

#include "service_led.h"
#include "service_volume.h"
#include "service_brightness.h"
#include "service_button.h"
#include "service_camera.h"
#include "service_alarm.h"

#include "voice_msg.h"
#include "lisa_kv.h"
#include "wifi_manager/wifi_manager.h"
#include "app_datas.h"
#include "tone.h"
#include "voice_player_comm.h"
#include "app_player.h"

// ================== 双网络支持 ==================
#if CONFIG_LISA_NET
#include "netdev.h"

#if CONFIG_LISA_MODEM
#include <lwip/sockets.h>
#include <lwip/inet.h>
#include "lisa_modem_module.h"

#define MODEM_UART_DEVICE   "uart2"
#endif

// 网络优先级定义（数值越小优先级越高）
#define WIFI_PRIORITY       100     // WiFi 高优先级
#define MODEM_PRIORITY      500     // 4G 低优先级（备用网络）

// 网络状态监控回调
static void on_network_status_changed(struct netdev *netdev, enum netdev_cb_type type);
static int dual_network_init(void);
#endif
// ================================================

extern void listen_set_volume(int volume);
extern uint8_t app_ble_adv_start(uint8_t adv_id, uint8_t adv_type);

void factory_reset(void)
{
    LOGI("factory reset running...");
    lisa_kv_clear();
    LOGI("factory reset done.");
    LOGI("The system will restart after 300ms.");
    extern app_player_t *tone_player;
    app_player_play(tone_player, app_tone_get_url(TONE_ID_11));
    vTaskDelay(2000);
    extern void sys_platform_sw_full_reset(void);
    sys_platform_sw_full_reset();
}

static void voice_system_network_probe_success(void *unused, uint32_t msg_id, void *data, uint32_t len, void *user_data)
{
    service_alarm_init();
    LOGI("Network probe success, alarm service initialized");
}

static void button_changed(void *unused, uint32_t msg_id, void *data, uint32_t len, void *user_data)
{
    voice_msg_button_evt_t *evt = (voice_msg_button_evt_t *)data;

    if (evt->button_id == 2 && evt->action == VOICE_MSG_BUTTON_ACTION_REPEAT_CLICK) {
        factory_reset();
    }

    if (evt->button_id == 2 && evt->action == VOICE_MSG_BUTTON_ACTION_CLICK) {
        struct app_datas *app_datas = get_app_datas();
        if (app_datas && app_datas->wifi_connected == 0) {
            LOGI("K3 clicked in offline mode, entering BLE config mode");
            extern app_player_t *tone_player;
            app_player_play(tone_player, app_tone_get_url(TONE_ID_8));
            app_ble_adv_start(0, 1);
        }
    }
}

// ================== 双网络实现 ==================
#if CONFIG_LISA_NET

/**
 * @brief 网络状态变化回调函数
 *
 * 监控 WiFi 和 4G 网络状态变化，实现自动切换通知
 */
static void on_network_status_changed(struct netdev *netdev, enum netdev_cb_type type)
{
    const char *dev_name = netdev ? netdev->name : "unknown";

    switch (type) {
    case NETDEV_CB_STATUS_LINK_UP:
        LOGI("Network [%s] link up", dev_name);
        break;

    case NETDEV_CB_STATUS_LINK_DOWN:
        LOGI("Network [%s] link down", dev_name);
        if (strcmp(dev_name, "wifi0") == 0 || strcmp(dev_name, "wlan0") == 0) {
            LOGI("WiFi disconnected, switching to backup network (4G if available)");
        }
        break;

    case NETDEV_CB_STATUS_INTERNET_UP:
        LOGI("Network [%s] internet available", dev_name);
        // 网络就绪，可以开始 lschat 语音交互
        voice_msg_pub(VOICE_MSG_SYSTEM_NETWORK_PROBE_SUCCESS, NULL, 0);
        break;

    case NETDEV_CB_STATUS_INTERNET_DOWN:
        LOGW("Network [%s] internet unavailable", dev_name);
        break;

    default:
        break;
    }
}

/**
 * @brief 初始化双网络系统（WiFi + 4G）
 *
 * 系统架构：
 * - NetDev: 网络设备抽象层，管理多网卡
 * - WiFi: 优先级 100（高），WiFiManager 自动注册
 * - 4G: 优先级 500（低），手动初始化
 *
 * NetDev 自动选择优先级最高的可用网络：
 * - WiFi 可用 → 使用 WiFi（默认）
 * - WiFi 断开 → 自动切换到 4G（备用）
 * - WiFi 恢复 → 自动切回 WiFi
 */
static int dual_network_init(void)
{
    LOGI("=== Initializing Dual Network System (WiFi + 4G) ===");

    // 1. 初始化 NetDev 网络设备子系统
    if (netdev_init() != 0) {
        LOGE("Failed to initialize NetDev subsystem");
        return -1;
    }
    LOGI("NetDev subsystem initialized");

    // 2. WiFi 网络设备
    // WiFiManager 会自动初始化 WiFi 并注册到 NetDev
    // 设备名: "wifi0" 或 "wlan0"，优先级: 100
    LOGI("WiFi will be auto-registered by WiFiManager (priority 100)");

#if CONFIG_LISA_MODEM
    // 3. 初始化 4G Modem 模块（备用网络）
    LOGI("Initializing 4G Modem backup network...");
    vTaskDelay(pdMS_TO_TICKS(3000));  // 等待系统稳定

    if (!lisa_modem_module_init(MODEM_UART_DEVICE)) {
        LOGE("Failed to initialize 4G modem");
        LOGI("System will use WiFi only");
        // 4G 初始化失败不影响 WiFi 使用
        return 0;
    }
    LOGI("4G modem initialized successfully");

    // 4G Modem 内部已自动注册到 NetDev:
    // 设备名: "ml307"，优先级: 500
    LOGI("4G modem registered as backup network (priority 500)");
#endif

    // 4. 设置网络状态回调
    struct netdev *wifi_dev = netdev_get_by_name("wifi0");
    if (!wifi_dev) {
        wifi_dev = netdev_get_by_name("wlan0");
    }

    if (wifi_dev) {
        netdev_set_status_callback(wifi_dev, on_network_status_changed);
        LOGI("WiFi status callback registered");
    } else {
        LOGW("WiFi device not found yet, will be registered by WiFiManager");
    }

#if CONFIG_LISA_MODEM
    struct netdev *modem_dev = netdev_get_by_name("ml307");
    if (modem_dev) {
        netdev_set_status_callback(modem_dev, on_network_status_changed);
        LOGI("4G modem status callback registered");
    }
#endif

    LOGI("=== Dual Network System Ready ===");
    LOGI("Network priority: WiFi (100) > 4G (500)");
    LOGI("Automatic fallback to 4G when WiFi disconnected");

    return 0;
}

#endif
// ================================================

int main(int argc, char **argv)
{
    LOGI("Application version: %s-%s", PROJECT_VERSION_STR, PROJECT_VERSION_COMMIT);

    boot_watchdog_feed();

    voice_msg_sub(VOICE_MSG_SYSTEM_NETWORK_PROBE_SUCCESS, voice_system_network_probe_success, NULL);
    voice_msg_sub(VOICE_MSG_BUTTON_CHANGE, button_changed, NULL);

    service_led_init();
    service_volume_init();
    service_brightness_init();
    service_button_init();
    // #if !CONFIG_4G_MODULE
    // service_camera_init();
    // #endif

#if CONFIG_APPLICATION_UI
    extern int lisa_ui_init(void);
    lisa_ui_init();
#endif

    // ================== 双网络初始化 ==================
#if CONFIG_LISA_NET
    // 初始化双网络系统（WiFi + 4G 自动切换）
    dual_network_init();
#else
    // 原有的单独 WiFi 初始化逻辑（如果 CONFIG_LISA_NET 未启用）
    LOGI("Single WiFi network mode");
#endif
    // ================================================

    // 主循环
    while (1) {
        boot_watchdog_feed();
        vTaskDelay(pdMS_TO_TICKS(100));
    }

    return 0;
}