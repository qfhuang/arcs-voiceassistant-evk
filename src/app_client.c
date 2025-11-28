#define TAG "app_client"

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "app_tone.h"
#include "lisa_err.h"
#include "lisa_mem.h"
#include "lisa_log.h"
#include "app_client.h"
#include "app_player.h"
#include "pa_manager.h"
#include "lisa_typedef.h"
#include "evs_utils.h"
#include "app_algo.h"
#include "listen_audiomgr.h"
#include "audio_player.h"
#include "short_player.h"
#include "tts_player.h"
#include "sound_player.h"
#include "play_mode.h"
#include "listen_volume.h"
#include "tone.h"
#ifdef LISTEN_CLOUD
#include "app_cloud.h"
#endif
#include "listen_wifi.h"
#include "listen_system.h"
#include "assistant_controller.h"
#include "lisa_timer.h"
#include "test.h"
#include "alarm_aiui.h"
#include "lisa_aiui.h"
#include "config_parser.h"
#include "lisaui_manager.h"   /* 检查当前页面组 */
#include "user_groups.h"       /* LISAUI_GROUP_INDEX_SETTING */

static app_client_t *s_app_client = NULL;

#define LS_ALGO_KEYWORD_MAX_LEN (64)
#define WAKEUP_TIMEOUT_MS (3000)  // 唤醒后3秒超时

/* 唤醒状态管理 */
static bool s_is_wakeup_active = false;  // 唤醒状态标志
static lisa_timer_t *s_wakeup_timer = NULL;  // 唤醒超时定时器

static int offline_tone_play(const uint8_t *keyword)
{
	int tone_id = local_tone_get(keyword);
	if (tone_id < 0) {
		LISA_LOGE(TAG, "dont support this keyword: %s \n", keyword);
		return -1;
	}
	///提高唤醒响应速率
#ifdef LISTEN_CLOUD
	if(tone_id == 0) {
		// 播放网络未连接提示音
		listen_soundplayer_play(s_app_client->sound_player, TONE_ID_64, 0);
	}
#else
	listen_soundplayer_play(s_app_client->sound_player, tone_id, 0);
#endif
	
	return 0;
}

const char *app_client_voice_keywords_list[] = {
	"hai ti ni",
	"hei ti ni",
	"hai di ni",
	"hei di ni",
	"xiao xian xiao xian",
	"xiao mei xiao mei",
};

bool app_client_is_voice_keywords(const char *keyword)
{
    const Config *config = config_get();

	if (!config) {
		LOGE("config is not exist");
		return true;
	}

	if (!config->wake_up.voice.enable) {
		LOGE("wake up by voice is disabled");
		return false;
	}

	if (!config->wake_up.voice.keywords_filter) {
		LOGE("wake up without keywords filter");
		return true;
	}

    if (config->wake_up.voice.keywords.items) {
        for (size_t i = 0; i < config->wake_up.voice.keywords.count; i++) {
            if (config->wake_up.voice.keywords.items[i] &&
                strcmp(keyword, config->wake_up.voice.keywords.items[i]) == 0) {
                return true;
            }
        }
    }

	LOGE("wake up keywords %s not found", keyword);

    return false;
}

/* 唤醒超时回调函数 - 3秒后清除唤醒状态 */
static void wakeup_timeout_callback(void *arg)
{
    (void)arg;
    LISA_LOGI(TAG, "Wakeup timeout - clearing wakeup state");
    s_is_wakeup_active = false;
    
    if (s_wakeup_timer) {
        lisa_timer_delete(s_wakeup_timer);
        s_wakeup_timer = NULL;
    }
}

/* 清除唤醒状态和定时器 */
static void clear_wakeup_state(void)
{
    s_is_wakeup_active = false;
    
    if (s_wakeup_timer) {
        lisa_timer_stop(s_wakeup_timer);
        lisa_timer_delete(s_wakeup_timer);
        s_wakeup_timer = NULL;
    }
}

static void do_wakeup()
{
    if (!app_cloud_is_connected()) {
        /* 检查是否正在重试连接 */
        if (app_cloud_is_retrying()) {
            /* 正在重试连接，播放网络错误提示音65 */
            LISA_LOGW(TAG, "Network is retrying connection, play network error tone");
            listen_soundplayer_play(s_app_client->sound_player, TONE_ID_65, 0);
            return;
        }
        
        /* 未联网时播放提示音0，设置唤醒状态，启动3秒定时器 */
        LISA_LOGW(TAG, "server is not connected, play greeting tone and set wakeup state");
        listen_soundplayer_play(s_app_client->sound_player, TONE_ID_0, 0);
        
        /* 设置唤醒状态为激活 */
        s_is_wakeup_active = true;
        
        /* 清除旧定时器 */
        if (s_wakeup_timer) {
            lisa_timer_stop(s_wakeup_timer);
            lisa_timer_delete(s_wakeup_timer);
        }
        
        /* 启动3秒超时定时器 */
        s_wakeup_timer = lisa_timer_create(WAKEUP_TIMEOUT_MS, wakeup_timeout_callback, NULL);
        if (s_wakeup_timer) {
            lisa_timer_start(s_wakeup_timer);
            LISA_LOGI(TAG, "Wakeup timer started - 3 seconds timeout");
        } else {
            LISA_LOGE(TAG, "Failed to create wakeup timer");
        }
        
        return;
    }

    /* 联网时执行正常唤醒流程 */
    assist_controller_trigger_event(CONTROLLER_EVENT_STATE_AUDIO_WAKEUP, NULL, 0);
    // pa_manager_refresh(PA_MGR_ON, LS_PA_BASE_TIME, "wakeup");
// #ifdef LISTEN_CLOUD
//     app_cloud_wakeup(s_app_client->cloud);
// #endif

	// extern int haoxueduo_chat_start(const char *name);
	// haoxueduo_chat_start("Teeni");
	// assist_controller_trigger_event(CONTROLLER_EVENT_STATE_AUDIO_RECORD_START, NULL, 0);
}

static int voice_wakeup_runnable(void *arg)
{
    uint8_t keyword[LS_ALGO_KEYWORD_MAX_LEN] = {0};
    int ret = app_algo_keyword_and_kid_extract((const uint8_t *)arg, keyword, sizeof(keyword) - 1);

    lisa_mem_free(arg);

    if (ret != 0) {
        LISA_LOGE(TAG, "extra keyword fail");
        return -1;
    }

    /* 检查当前是否在设置页面，如果是则禁止唤醒和命令词 */
    lisaui_group_t *current_group = lisaui_manager_get_current_group();
    bool is_in_setting_group = (current_group && current_group->info.id == LISAUI_GROUP_INDEX_SETTING);
    
    if (is_in_setting_group) {
        LISA_LOGW(TAG, "In setting page, voice wakeup and commands are disabled: %s", keyword);
        return 0;
    }

    /* 检查是否是唤醒词 */
    if (app_client_is_voice_keywords((const char *)keyword) == true) {
        /* 是唤醒词，执行唤醒流程 */
        LISA_LOGI(TAG, "wakeup keyword: %s", keyword);
        do_wakeup();
        return 0;
    }

    /* 未联网情况下的命令词处理 */
    if (!app_cloud_is_connected()) {
        /* 检查是否处于唤醒状态 */
        if (!s_is_wakeup_active) {
            /* 未唤醒，忽略命令词 */
            LISA_LOGW(TAG, "Command word ignored (not awake): %s - please say wakeup word first", keyword);
            return 0;
        }
        
        /* 处于唤醒状态，处理命令词 */
        LISA_LOGI(TAG, "Command word detected (offline): %s", keyword);
        listen_soundplayer_play(s_app_client->sound_player, TONE_ID_106, 0);
        
        /* 离线模式下不清除唤醒状态，让用户可以连续说多个命令词 */
        /* 重置超时定时器，给用户更多时间说下一个命令 */
        if (s_wakeup_timer) {
            lisa_timer_stop(s_wakeup_timer);
            lisa_timer_start(s_wakeup_timer);
            LISA_LOGI(TAG, "Wakeup timer reset - %d seconds timeout for next command", WAKEUP_TIMEOUT_MS/1000);
        }
        LISA_LOGI(TAG, "Command word processed, wakeup state remains active for more commands");

        /* TODO: 这里可以添加本地命令词处理逻辑 */
    } else {
        /* 联网状态下不打印，命令词会通过语音识别发送到云端处理 */
        LISA_LOGD(TAG, "Command word detected (online, will be handled by cloud): %s", keyword);
    }

    return 0;
}

static int btn_wakeup_runnable(void *arg)
{
    do_wakeup();

    return 0;
}

void app_btn_wakeup(void)
{
    int mode = lisa_aiui_get_interactive_mode();

    if (mode != INTER_BUTTON) {
        LISA_LOGW(TAG, "not in button wakeup mode, current mode: %d", mode);
        return;
    }

    evs_handler_post_runnable(btn_wakeup_runnable, NULL);
}

// 全局定时器变量
static lisa_timer_t *g_btn_release_timer = NULL;

// 定时器回调函数，在按键松手1秒后触发界面恢复
static void btn_release_timeout_callback(void *arg)
{
    (void)arg; // 避免未使用参数警告
    
    LISA_LOGI(TAG, "Button release timeout - triggering UI recovery to default state");
    
    // 触发界面恢复到默认状态
    assist_controller_trigger_event(CONTROLLER_EVENT_STATE_AUDIO_PRE_IDLE, NULL, 0);
    
    // 清理定时器
    if (g_btn_release_timer) {
        lisa_timer_delete(g_btn_release_timer);
        g_btn_release_timer = NULL;
    }
}

// 取消按键松手定时器的公共函数
void app_btn_cancel_release_timer(void)
{
    if (g_btn_release_timer) {
        lisa_timer_stop(g_btn_release_timer);
        lisa_timer_delete(g_btn_release_timer);
        g_btn_release_timer = NULL;
        LISA_LOGI(TAG, "Button release timer cancelled");
    }
}

void app_btn_wakeup_release(void)
{
    int mode = lisa_aiui_get_interactive_mode();

    if (mode != INTER_BUTTON) {
        LISA_LOGW(TAG, "not in button wakeup mode, current mode: %d", mode);
        return;
    }

    extern void recognizer_manual_stop(void);
    recognizer_manual_stop();
    
    // 停止之前的定时器（如果存在）
    app_btn_cancel_release_timer();
    
    // 创建1秒定时器
    g_btn_release_timer = lisa_timer_create(2000, btn_release_timeout_callback, NULL);
    if (g_btn_release_timer) {
        lisa_timer_start(g_btn_release_timer);
        LISA_LOGI(TAG, "Started 1s timer for UI recovery after button release");
    } else {
        LISA_LOGE(TAG, "Failed to create button release timer");
    }
}

void app_client_wakeup(const uint8_t *data, uint32_t len)
{

    int mode = lisa_aiui_get_interactive_mode();

    if (mode != INTER_ONESHOT && mode != INTER_CONTINUE) {
        LISA_LOGW(TAG, "not in voice wakeup mode, current mode: %d", mode);
        return;
    }

    // 此处需要放到evs_event线程中运行, 否则会阻塞核间通信
    uint8_t *info = lisa_mem_alloc(sizeof(uint8_t) * (len + 1));
    LISA_LOGD(TAG, "Wakeup: %s", data);
    if (info) {
        memcpy(info, data, len);
        info[len] = '\0';
        evs_handler_post_runnable(voice_wakeup_runnable, (void *)info);
    }
}

static int _handle_esr_timeout_runnable(void *arg)
{
	LISA_LOGD(TAG, "esr timeout");
	return 0;
}

void app_client_algo_timeout()
{
	// 此处需要放到evs_event线程中运行, 否则可能会阻塞核间通信
	evs_handler_post_runnable(_handle_esr_timeout_runnable, NULL);
}

/**
 * @brief 	停止 Client
 */
void app_client_stop()
{
	if (s_app_client) {
		if (s_app_client->sound_player) {
			s_app_client->sound_player->stop(s_app_client->sound_player, false);
		}
		if (s_app_client->tts_player) {
			s_app_client->tts_player->stop(s_app_client->tts_player);
		}
		if (s_app_client->audio_player) {
			s_app_client->audio_player->stop(s_app_client->audio_player, false);
		}
		if (s_app_client->short_player) {
			listen_shortplayer_stop(s_app_client->short_player);
		}
	}
}

static int alarm_aiui_runnable(void *arg)
{
	const char fmt_with_text[] = "你有一个 %s 的提醒请不要忘记";
	const char fmt_no_text[] = "你有一个提醒请不要忘记";

	/* 先播放本地提示音 */
	listen_soundplayer_play(s_app_client->sound_player, TONE_ID_94, 0);

    //delay 4s
    vTaskDelay(pdMS_TO_TICKS(4000));
	/* 然后播放云端TTS */
	if (arg) {
		/* 有提示文本 */
		char *s = lisa_mem_alloc(sizeof(fmt_with_text) + strlen((const char *)arg) + 1);
		if (s) {
			sprintf(s, fmt_with_text, (const char *)arg);
			app_cloud_tts(s);
			lisa_mem_free(s);
		}
		lisa_mem_free(arg);
	} else {
		/* 没有提示文本 */
		app_cloud_tts(fmt_no_text);
	}

	return 0;
}

// 将timestamp转换为显示格式
static void format_alarm_timestamp(uint64_t timestamp, char *time_str, size_t time_size, char *date_str, size_t date_size)
{
	time_t alarm_time = (time_t)timestamp;
	struct tm *tm_info = localtime(&alarm_time);
	
	if (tm_info) {
		// 格式化时间 "HH:MM"
		strftime(time_str, time_size, "%H:%M", tm_info);
		
		// 格式化日期 "MM月DD日 周X"
		const char *weekdays[] = {"周日", "周一", "周二", "周三", "周四", "周五", "周六"};
		snprintf(date_str, date_size, "%d月%d日 %s", 
				tm_info->tm_mon + 1, tm_info->tm_mday, weekdays[tm_info->tm_wday]);
	} else {
		// 备用默认值
		strncpy(time_str, "7:00", time_size - 1);
		strncpy(date_str, "4月3日 周四", date_size - 1);
	}
}

static void alarm_aiui_user_callback(uint64_t timestamp, const uint8_t *text)
{
	char *s = NULL;

    LISA_LOGI(TAG, "alarm_aiui_user_callback, timestamp:%lld, text:%s, %p", timestamp, text, text);

	// 显示闹钟响起页面
	char time_str[16];
	char date_str[32];
	format_alarm_timestamp(timestamp, time_str, sizeof(time_str), date_str, sizeof(date_str));
	
	LISA_LOGI(TAG, "Alarm triggered! Showing alarm ring page with time: %s, date: %s", time_str, date_str);
	
	// 调用闹钟响起页面
	int result = show_alarm_ring_page_with_time(time_str, date_str);
	if (result != 0) {
		LISA_LOGW(TAG, "Failed to show alarm ring page, error: %d", result);
	}

	if (text && strlen((const char *)text) > 0) {
		s = lisa_mem_alloc(strlen((const char *)text) + 1);
		if (s) {
			strcpy(s, (const char *)text);
		}
	}

	evs_handler_post_runnable(alarm_aiui_runnable, s);
}

/** SNTP Synced */
static void _ls_sntp_synced_callback(void)
{
	LISA_LOGI(TAG, "sntp synced");
#ifdef LISTEN_CLOUD
	app_cloud_ntp_ok(NULL);
#endif
	extern lisa_err_t lisa_aiui_active(void);
	lisa_aiui_active();
	// 闹钟初始化已在app_client_create()中提前执行，此处不再重复调用
	// 时间同步后，清理已过期的闹钟
	extern void alarm_aiui_cleanup_expired(void);
	alarm_aiui_cleanup_expired();
	LISA_LOGI(TAG, "Expired alarms cleaned up after time sync");
#ifdef LISTEN_CLOUD
	app_cloud_process_wifi_connected(s_app_client->cloud);
#endif
}

static void _ls_wifi_status_cb(ls_wifi_status_t status)
{
	LISA_LOGI(TAG, "_ls_wifi_status_cb, wifi status: %d", status);
	if (status == LS_WIFI_STA_CONNECTED) {
		// start sntp
		ls_sys_sntp_start(_ls_sntp_synced_callback);

	} else if (status == LS_WIFI_STA_DISCONNECTED) {
	#ifdef LISTEN_CLOUD
		app_cloud_process_wifi_disconnected(s_app_client->cloud);
	#endif
	}
}

app_client_t *app_client_create()
{
	app_client_t *handle = lisa_mem_calloc(1, sizeof(app_client_t));
	s_app_client = handle;

	if (handle) {
		// Wifi init
		ls_wifi_init(_ls_wifi_status_cb);

		// 闹钟初始化 - 从NVS读取闹钟信息，不需要等待网络连接
		alarm_aiui_init(alarm_aiui_user_callback);

		// 播放器模块初始化
		app_player_init();
		listen_volume_init();
		
		handle->audio_mgr = listen_audiomgr_create();
		handle->play_mode = listen_play_mode_create();
		handle->short_player = listen_shortplayer_create();
		handle->audio_player = listen_audioplayer_create(handle->audio_mgr, handle->play_mode);
		handle->tts_player = listen_ttsplayer_create(handle->audio_mgr);
		handle->sound_player = listen_soundplayer_create(handle->audio_mgr);

#ifdef LISTEN_CLOUD
		handle->cloud = app_cloud_create(handle);
#endif

	}
	LISA_LOGD(TAG, "APP client create [E]");
	return handle;
}

app_client_t *app_client_get_instance()
{
	return s_app_client;
}

#define UAS_REC_FRM_SAMPS       	256     // samples/frame
#define UAS_REC_CHANNELS        	5       // channels, stero
#define LS_RECORD_REC_CHANNEL_NUM 	(UAS_REC_CHANNELS - 1)
static short s_record_rec_buf[UAS_REC_FRM_SAMPS] = {0};
#define LS_RECORD_ONE_CHNNEL_SIZE (512)

#include "shell.h"
#include "lsfs.h"
static struct lsfs_file_t s_audio_capture_file;
static volatile bool s_audio_capture = false;
static volatile bool s_audio_capture_write = false;

void app_client_record(const char *audio, int len)
{
	if (!s_app_client) return;

	short(*uac_rec)[UAS_REC_CHANNELS] = (short int (*)[5])audio;
	for (int i = 0; i < UAS_REC_FRM_SAMPS; i++) {
		s_record_rec_buf[i] = uac_rec[i][3];
	}
	if (s_audio_capture) {
		s_audio_capture_write = true;
		int r = lsfs_write(&s_audio_capture_file, audio, len);
		if (r <= 0) {
			LISA_LOGE(TAG, "write file failed, err: %d", r);
		}
		s_audio_capture_write = false;
	}
#ifdef LISTEN_CLOUD
	app_cloud_audio(s_app_client->cloud, (const char*)s_record_rec_buf, LS_RECORD_ONE_CHNNEL_SIZE);
#endif
}

static int shell_audio_capture(int argc, char **argv)
{
    int r;

    if (argc < 2) {
        return -1;
    }

    if (strncmp(argv[1], "on", 2) == 0) {
        if (s_audio_capture == false) {
            lsfs_file_t_init(&s_audio_capture_file);
            r = lsfs_open(&s_audio_capture_file, "/SD:/audio_capture.pcm", LSFS_O_WRITE | LSFS_O_CREATE | LSFS_O_TRUNC);
            if (r != 0) {
				shellPrint(shellGetCurrent(), "open file failed, err: %d\r\n", r);
            } else {
				s_audio_capture = true;
				shellPrint(shellGetCurrent(), "open file success, audio capture on\r\n");
			}
        }
    } else if (strncmp(argv[1], "off", 3) == 0) {
        if (s_audio_capture) {
            while (s_audio_capture_write) {
                vTaskDelay(pdMS_TO_TICKS(50));
            }
            lsfs_close(&s_audio_capture_file);
            s_audio_capture = false;
			shellPrint(shellGetCurrent(), "close file success, audio capture off\r\n");
        }
    }

    return 0;
}
SHELL_EXPORT_CMD(SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN, audio_capture,
                 shell_audio_capture, "audio capture");

static int wakeup_test_runnable(void *arg)
{
	app_cloud_wakeup(s_app_client->cloud);
	return 0;
}
#include "lisa_thread.h"

static void _client_wakeup_func(void *arg)
{
	evs_handler_post_runnable(wakeup_test_runnable, NULL);
	int left = test_pcm_len;
	while (left >= LS_RECORD_ONE_CHNNEL_SIZE) {
		app_cloud_audio(s_app_client->cloud, test_pcm + test_pcm_len - left, LS_RECORD_ONE_CHNNEL_SIZE);
		left -= LS_RECORD_ONE_CHNNEL_SIZE;
		lisa_thread_mdelay(16);
	}
}

void client_wakeup_test()
{
	lisa_thread_attr_t attr;
	attr.stack_size = 4096;
	attr.priority = LISA_OS_PRIORITY_NORMAL;
	attr.name = (uint8_t *)"wakeup_test";
	lisa_thread_create(&attr, _client_wakeup_func, NULL);
}

void app_main(void)
{
	app_client_create();
}

void handle_stop_play(void)
{
	app_client_stop();
}