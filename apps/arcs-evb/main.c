#include "FreeRTOS.h"
#include "task.h"
#include "project_version.h"
#include "uboot_wdt_api.h"

#define TAG "main"

#include "lisa_log.h"
#if CONFIG_MIDDLEWARE_ALARM
#include "alarm_aiui.h"
#endif

#include "service_led.h"
#include "service_volume.h"
#include "service_brightness.h"
#include "service_button.h"
#include "service_camera.h"
#if CONFIG_MIDDLEWARE_ALARM
#include "service_alarm.h"
#endif

#include "pdk_msg.h"
#include "lisa_kv.h"
#if CONFIG_WIFI_MANAGER
#include "wifi_manager/wifi_manager.h"
#endif
#include "app_datas.h"
#include "tone.h"
#include "pdk_player_comm.h"
#include "app_player.h"
#include "lisa_ble_api.h"
#include "startup_trace.h"

extern void listen_set_volume(int volume);
extern uint8_t app_ble_adv_start(uint8_t adv_id, uint8_t adv_type);
extern void evb_ble_auth_info_init(void);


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

#if CONFIG_MIDDLEWARE_ALARM
static void pdk_system_network_probe_success(void *unused, uint32_t msg_id, void *data, uint32_t len, void *user_data)
{
    service_alarm_init();
}
#endif

static void button_changed(void *unused, uint32_t msg_id, void *data, uint32_t len, void *user_data)
{
    pdk_msg_button_evt_t *evt = (pdk_msg_button_evt_t *)data;

    if (evt->button_id == 2 && evt->action == PDK_MSG_BUTTON_ACTION_REPEAT_CLICK) {
        factory_reset();
    }

    if (evt->button_id == 2 && evt->action == PDK_MSG_BUTTON_ACTION_CLICK) {
        struct app_datas *app_datas = get_app_datas();
        if (app_datas && app_datas->wifi_connected == 0) {
            LOGI("K3 clicked in offline mode, entering BLE config mode");
            extern app_player_t *tone_player;
            app_player_play(tone_player, app_tone_get_url(TONE_ID_8));
            app_ble_adv_start(0, LISA_BLE_ADV_GEN);
        }
    }
}

int main(int argc, char **argv)
{
    startup_trace_mark("app.main.begin");
    LOGI("Application version: %s-%s", PROJECT_VERSION_STR, PROJECT_VERSION_COMMIT);

    uboot_wdt_feed();

    evb_ble_auth_info_init();
    startup_trace_mark("app.auth_info.done");

#if CONFIG_MIDDLEWARE_ALARM
    pdk_msg_sub(PDK_MSG_SYSTEM_NETWORK_PROBE_SUCCESS, pdk_system_network_probe_success, NULL);
#endif
    pdk_msg_sub(PDK_MSG_BUTTON_CHANGE, button_changed, NULL);

    service_led_init();
    service_volume_init();
    service_brightness_init();
    service_button_init();
    #if !CONFIG_LISA_MODEM
    service_camera_init();
    #endif


#if CONFIG_APPLICATION_UI
    extern int lisa_ui_init(void);
    lisa_ui_init();
    startup_trace_mark("app.ui_init.done");
#endif
    vTaskDelay(pdMS_TO_TICKS(3000));
    while (1) {
        uboot_wdt_feed();
        vTaskDelay(pdMS_TO_TICKS(100));
    }

    return 0;
}
