#ifndef __PDK_MSG_H__
#define __PDK_MSG_H__

#include <stdint.h>
#include <string.h>

#include "pdk_msg_structure.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Domain */
enum {
    PDK_DOMAIN_APPLICATION = 0, /* 由应用程序自行定义 */
    PDK_DOMAIN_SYSTEM,
    PDK_DOMAIN_INVOKE,
    PDK_DOMAIN_POWER,
    PDK_DOMAIN_PLATFORM,
    PDK_DOMAIN_WIFI,
    PDK_DOMAIN_BLE,
    PDK_DOMAIN_BUTTON,
    PDK_DOMAIN_WAKEUP,
    PDK_DOMAIN_CLOUD,
    PDK_DOMAIN_PLAYER,
    PDK_DOMAIN_RECORD,
    PDK_DOMAIN_ALARM,
    PDK_DOMAIN_RECOGNIZED,
    PDK_DOMAIN_PLAY_CONTROL,
    PDK_DOMAIN_SCAN,  /* 扫描域 */
    PDK_DOMAIN_FD,
    PDK_DOMAIN_PALM,
    PDK_DOMAIN_MAX,
};

#define PDK_MSG_ID(domain, evt) (((domain) << 16) | (evt))
#define PDK_MSG_DOMAIN(msg) ((msg) >> 16)
#define PDK_MSG_EVT(msg)    ((msg) & 0xffff)

typedef enum {
    PDK_MSG_BUTTON_ACTION_PRESS_DOWN = 0,
    PDK_MSG_BUTTON_ACTION_CLICK,
    PDK_MSG_BUTTON_ACTION_DOUBLE_CLICK,
    PDK_MSG_BUTTON_ACTION_TRIPLE_CLICK,
    PDK_MSG_BUTTON_ACTION_QUADRUPLE_CLICK,
    PDK_MSG_BUTTON_ACTION_QUINTUPLE_CLICK,
    PDK_MSG_BUTTON_ACTION_SEXTUPLE_CLICK,
    PDK_MSG_BUTTON_ACTION_SEPTUPLE_CLICK,
    PDK_MSG_BUTTON_ACTION_REPEAT_CLICK,
    PDK_MSG_BUTTON_ACTION_SHORT_START,
    PDK_MSG_BUTTON_ACTION_SHORT_UP,
    PDK_MSG_BUTTON_ACTION_LONG_START,
    PDK_MSG_BUTTON_ACTION_LONG_UP,
    PDK_MSG_BUTTON_ACTION_LONG_HOLD,
    PDK_MSG_BUTTON_ACTION_LONG_HOLD_UP,
    PDK_MSG_BUTTON_ACTION_UNKNOWN,
} pdk_msg_button_action_t;

typedef struct {
    uint8_t button_id;
    pdk_msg_button_action_t action;
} pdk_msg_button_evt_t;

struct pdk_msg_audio_item {
    uint8_t playable;
    union {
        char id[32];
        char url[512];
    };
    char name[64];
} __attribute__((packed));

struct pdk_msg_audio_items {
    uint32_t cnt;
    struct pdk_msg_audio_item items[0];
} __attribute__((packed));

struct pdk_invoke_rsp {
    int err;
    uint8_t data[0];
};

typedef void (*pdk_invoke_worker_t)(void *, uint32_t);
typedef void (*pdk_invoke_sync_worker_t)(void *, uint32_t, struct pdk_invoke_rsp *);

enum {
    /* System事件 */
    PDK_MSG_SYSTEM_START = PDK_MSG_ID(PDK_DOMAIN_SYSTEM, 0),
    PDK_MSG_SYSTEM_NETWORK_PROBE_SUCCESS,
    PDK_MSG_SYSTEM_NETWORK_PROBE_FAIL,
    PDK_MSG_SYSTEM_NETWORK_IP_READY, /* 通用网络IP就绪（4G/WiFi等） */
    PDK_MSG_SYSTEM_NETWORK_MODEM_FAIL,
    PDK_MSG_SYSTEM_WORK_MODE_CHANGED, /* int32_t: 新工作模式 0-4 */
    PDK_MSG_SYSTEM_MAX,

    /* WORKQ */
    PDK_MSG_INVOKE_START = PDK_MSG_ID(PDK_DOMAIN_INVOKE, 0),
    /*
     * 注意: 应用层不要监听INVOKE相关
     * 如需要代理执行, 请调用pdk_invoke接口
     */
    PDK_MSG_INVOKE_SUBMIT,
    PDK_MSG_INVOKE_SYNC_SUBMIT,

    /* Power事件 */
    PDK_MSG_POWER_START = PDK_MSG_ID(PDK_DOMAIN_POWER, 0),
    PDK_MSG_POWER_MAX,

    /* Platform事件 */
    PDK_MSG_PLATFORM_START = PDK_MSG_ID(PDK_DOMAIN_PLATFORM, 0),
    PDK_MSG_PLATFORM_READY = PDK_MSG_PLATFORM_START,
    PDK_MSG_DEVICE_READY,
    PDK_MSG_PLATFORM_MAX,

    /* WIFI事件 */
    PDK_MSG_WIFI_START = PDK_MSG_ID(PDK_DOMAIN_WIFI, 0),
    PDK_MSG_WIFI_CONNECTED = PDK_MSG_WIFI_START,
    PDK_MSG_WIFI_DISCONNECTED,
    PDK_MSG_WIFI_SCAN_DONE,
    PDK_MSG_WIFI_IP_GOT,
    PDK_MSG_WIFI_MAX,

    /* BLE事件 */
    PDK_MSG_BLE_START = PDK_MSG_ID(PDK_DOMAIN_BLE, 0),
    PDK_MSG_BLE_CONNECT_DONE = PDK_MSG_BLE_START,
    PDK_MSG_BLE_DISCONNECT_DONE,
    PDK_MSG_BLE_SCAN_DONE,
    PDK_MSG_BLE_MAX,

    /* BT Classic事件（复用BLE域，event从10开始避免冲突） */
    PDK_MSG_BT_SCAN_RESULT = PDK_MSG_ID(PDK_DOMAIN_BLE, 10),
    PDK_MSG_BT_SCAN_DONE,
    PDK_MSG_BT_STATE_CHANGED,
    PDK_MSG_BT_EVENT,
    PDK_MSG_BT_PLAY_STATE_CHANGED,
    PDK_MSG_BT_MAX,

    PDK_MSG_BUTTON_START = PDK_MSG_ID(PDK_DOMAIN_BUTTON, 0),
    PDK_MSG_BUTTON_CHANGE = PDK_MSG_BUTTON_START,
    PDK_MSG_BUTTON_MAX,
    /* WAKEUP事件 */
    PDK_MSG_WAKEUP_START = PDK_MSG_ID(PDK_DOMAIN_WAKEUP, 0),
    PDK_MSG_WAKEUP_KEYWORD = PDK_MSG_WAKEUP_START,
    PDK_MSG_WAKEUP_COMMAND,
    PDK_MSG_WAKEUP_RECOGNIZED_START,
    PDK_MSG_WAKEUP_RECOGNIZED_FINISH,
    PDK_MSG_WAKEUP_BUTTON,
    PDK_MSG_WAKEUP_BUTTON_START,
    PDK_MSG_WAKEUP_BUTTON_STOP,
    PDK_MSG_WAKEUP_AT_DIALOG_START,
    PDK_MSG_WAKEUP_AT_DIALOG_STOP,
    PDK_MSG_WAKEUP_MAX,

    /* Face Detect事件 */
    PDK_MSG_FD_START = PDK_MSG_ID(PDK_DOMAIN_FD, 0),
    PDK_MSG_FD_RESULT = PDK_MSG_FD_START, /* fd_service_result_t * */
    PDK_MSG_FD_NO_FACE,                   /* fd_service_result_t * */
    PDK_MSG_FD_MAX,

    /* Palm事件 */
    PDK_MSG_PALM_START = PDK_MSG_ID(PDK_DOMAIN_PALM, 0),
    PDK_MSG_PALM_RESULT = PDK_MSG_PALM_START, /* palm_service_result_t * */
    PDK_MSG_PALM_NO_PALM,                     /* palm_service_result_t * */
    PDK_MSG_PALM_MAX,

    /* LSChat事件 */
    PDK_MSG_CLOUD_START = PDK_MSG_ID(PDK_DOMAIN_CLOUD, 0),
    PDK_MSG_CLOUD_CONNECTING = PDK_MSG_CLOUD_START,
    PDK_MSG_CLOUD_CONNECTED,
    PDK_MSG_CLOUD_DISCONNECTED,
    PDK_MSG_CLOUD_RECONNECTING,
    PDK_MSG_CLOUD_ERROR,
    PDK_MSG_CLOUD_CLOUD_AUTH_FAILED,
    PDK_MSG_CLOUD_CLOUD_AUTH_SUCCESS,
    PDK_MSG_CLOUD_SESSION_STARTING,
    PDK_MSG_CLOUD_SESSION_STARTED,
    PDK_MSG_CLOUD_SESSION_FINISHED,
    PDK_MSG_CLOUD_TTS_URL,
    PDK_MSG_CLOUD_IAT_START,
    PDK_MSG_CLOUD_IAT_UPDATE,
    PDK_MSG_CLOUD_IAT_END,
    PDK_MSG_CLOUD_TTS_TEXT_START,
    PDK_MSG_CLOUD_TTS_TEXT_UPDATE,
    PDK_MSG_CLOUD_TTS_TEXT_END,
    PDK_MSG_CLOUD_MCP,
    PDK_MSG_CLOUD_MCP_CALL_RESP, /* char * */
    PDK_MSG_CLOUD_AUDIO_URL,     /* char * */
    PDK_MSG_CLOUD_AUDIO_ITEM,    /* struct pdk_msg_audio_items * */
    PDK_MSG_CLOUD_RECOGNIZED_COMMAND,
    PDK_MSG_CLOUD_RECOGNIZED_COMMAND_WITH_TIMER,/*定时控制命令*/
    PDK_MSG_CLOUD_VAD,
    PDK_MSG_CLOUD_EMOJI,
    PDK_MSG_CLOUD_MCP_EMOJI,
    PDK_MSG_CLOUD_MCP_CHAT_EXIT,
    PDK_MSG_CLOUD_MCP_IMAGE_RECOGNITION, /* char * */
    PDK_MSG_CLOUD_ROLE_SETTING_QRCODE,
    PDK_MSG_CLOUD_VPR_INFO,
    PDK_MSG_CLOUD_VPR_FEATURE,
    PDK_MSG_CLOUD_SPEAKER_PROFILE, /* pdk_msg_cloud_speaker_profile_t */
    PDK_MSG_CLOUD_STANDBY_TEXTS, /* char * banner json */
    PDK_MSG_CLOUD_SHOW_QRCODE,   /* char * json with url, message, err_code */
    PDK_MSG_CLOUD_OPEN_INFO,
    PDK_MSG_CLOUD_RESULT_DATA,   /* char * result.data json */
    PDK_MSG_CLOUD_MAX,

    /* Player事件 */
    PDK_MSG_PLAYER_START = PDK_MSG_ID(PDK_DOMAIN_PLAYER, 0),
    PDK_MSG_PLAYER_TTS_PLAYING,
    PDK_MSG_PLAYER_TTS_PAUSED,
    PDK_MSG_PLAYER_TTS_STOPED,
    PDK_MSG_PLAYER_TTS_ERROR,
    PDK_MSG_PLAYER_MAX,

    /* Record事件 */
    PDK_MSG_RECORD_START = PDK_MSG_ID(PDK_DOMAIN_RECORD, 0),
    PDK_MSG_RECORD_MAX,

    /* Alarm事件 */
    PDK_MSG_ALARM_START = PDK_MSG_ID(PDK_DOMAIN_ALARM, 0),
    PDK_MSG_ALARM_TRIGGER,
    PDK_MSG_ALARM_CREATE,
    PDK_MSG_ALARM_DELETE,
    PDK_MSG_ALARM_QUERY,
    PDK_MSG_ALARM_MAX,

    /*命令词处理事件*/
    PDK_MSG_RECOGNIZED_START = PDK_MSG_ID(PDK_DOMAIN_RECOGNIZED, 0),
    PDK_MSG_RECOGNIZED_ONLINE_COMMAND = PDK_MSG_RECOGNIZED_START,
    PDK_MSG_RECOGNIZED_OFFLINE_COMMAND,
    PDK_MSG_RECOGNIZED_SESSION_FINISH,
    PDK_MSG_RECOGNIZED_MAX,

    /* PlayControl事件 */
    PDK_MSG_PLAY_CONTROL_START = PDK_MSG_ID(PDK_DOMAIN_PLAY_CONTROL, 0),
    PDK_MSG_PLAY_CONTROL_PLAY,
    PDK_MSG_PLAY_CONTROL_PAUSE,
    PDK_MSG_PLAY_CONTROL_NEXT,
    PDK_MSG_PLAY_CONTROL_PREVIOUS,
    PDK_MSG_PLAY_CONTROL_REPLAY,
    PDK_MSG_PLAY_CONTROL_MAX,

    /* Scan事件 */
    PDK_MSG_SCAN_START = PDK_MSG_ID(PDK_DOMAIN_SCAN, 0),
    PDK_MSG_SCAN_STOP,
    PDK_MSG_SCAN_ABORT,
    PDK_MSG_SCAN_OCR_START,
    PDK_MSG_SCAN_OCR_RESULT,
    PDK_MSG_SCAN_TTS_ORIGINAL_START,
    PDK_MSG_SCAN_TTS_ORIGINAL_DONE,
    PDK_MSG_SCAN_TRANSLATION_RESULT,
    PDK_MSG_SCAN_TTS_TRANSLATED_START,
    PDK_MSG_SCAN_TTS_TRANSLATED_DONE,
    PDK_MSG_SCAN_COMPLETED,
    PDK_MSG_SCAN_ERROR,
    PDK_MSG_SCAN_MAX,
};

struct pdk_msg_wakeup {
    char keyword[64];
};

static inline int pdk_msg_audio_item_is_url(const struct pdk_msg_audio_item *item)
{
    if (item == NULL) {
        return 0;
    }

    return (strncmp(item->url, "http://", 7U) == 0) ||
           (strncmp(item->url, "https://", 8U) == 0) ||
           (strncmp(item->url, "mem://", 6U) == 0);
}

typedef void (*pdk_msg_cb_t)(void *unused, uint32_t msg_id, void *data, uint32_t len, void *user_data);

int pdk_msg_init(void);
int pdk_msg_pub(uint32_t msg_id, void *data, uint32_t len);
int pdk_msg_sub(uint32_t msg_id, pdk_msg_cb_t cb, void *user_data);
int pdk_msg_unsub(uint32_t msg_id, pdk_msg_cb_t cb);

int pdk_invoke(pdk_invoke_worker_t worker, void *data, uint32_t len);
int pdk_invoke_sync(pdk_invoke_sync_worker_t worker, void *data, uint32_t len, struct pdk_invoke_rsp *rsp,
                      uint32_t timeout);
#ifdef __cplusplus
}
#endif

#endif
