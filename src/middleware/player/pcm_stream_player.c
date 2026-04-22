#define TAG "pcm_stream_player"

#include "pcm_stream_player.h"
#include <stdio.h>
#include <string.h>
#include <stdbool.h>
#include "app_player.h"
#include "lisa_log.h"
#include "lisa_mem.h"
#include "lisa_player.h"
#include "lisa_semaphore.h"
#include "pa_manager.h"
#include "player_mgr.h"

#define PCM_STREAM_CHANNELS (1)
#define PCM_STREAM_BITS     (16)
#define PCM_STREAM_PAUSE_WAIT_TIMEOUT (1000)

typedef enum {
    PCM_STREAM_STATE_IDLE = 0,
    PCM_STREAM_STATE_PREPARING,
    PCM_STREAM_STATE_PLAYING,
    PCM_STREAM_STATE_PAUSED_BY_FOCUS,
    PCM_STREAM_STATE_FINISHING,
    PCM_STREAM_STATE_ERROR,
} pcm_stream_state_e;

struct pcm_stream_player_s {
    int m_id;
    char *m_name;
    focus_state_e m_focus_state;
    PlayerEvt m_play_state;
    pcm_stream_state_e m_stream_state;
    bool m_is_preparing;
    bool m_pause_preparing;
    bool m_finish_requested;
    bool m_manual_resume_required;
    uint32_t m_sample_rate;
    listen_audiomgr_t *m_audio_mgr;
    PLAYER_HANDLE m_player;
    lisa_semaphore_t *pause_sema;
    pcm_stream_player_callback_t *m_callback;
};

/*
 * player_mgr 目前只会创建一个 PCM_STREAM 实例，而 listen_audiomgr 的焦点回调
 * 没有携带用户上下文，因此这里使用单实例指针做回调桥接。
 */
static pcm_stream_player_t *s_pcm_stream_player = NULL;

static void _pcm_stream_notify_status(pcm_stream_player_t *handle, uint16_t status)
{
    if (handle != NULL && handle->m_callback != NULL && handle->m_callback->on_play_state != NULL) {
        handle->m_callback->on_play_state(status);
    }
}

static void _pcm_stream_notify_focus(pcm_stream_player_t *handle, focus_state_e state, int by_which)
{
    if (handle != NULL && handle->m_callback != NULL && handle->m_callback->on_focus_state != NULL) {
        handle->m_callback->on_focus_state(state, by_which);
    }
}

static void _pcm_stream_reset_state(pcm_stream_player_t *handle, pcm_stream_state_e next_state)
{
    if (handle == NULL) {
        return;
    }

    handle->m_stream_state = next_state;
    handle->m_is_preparing = false;
    handle->m_pause_preparing = false;
    handle->m_finish_requested = false;
    handle->m_manual_resume_required = false;
    handle->m_sample_rate = 0;
    handle->m_play_state = PLAYER_EVT_INIT;
}

static bool _pcm_stream_is_recognize_player(int by_which)
{
    player_config_t *config;

    if (by_which < 0) {
        return false;
    }

    config = player_mgr_get_config(by_which);
    return config != NULL && config->fg_action == PLAY_ACTION_RECOGNIZE;
}

static void _pcm_stream_release_focus(pcm_stream_player_t *handle)
{
    if (handle != NULL && handle->m_audio_mgr != NULL && handle->m_focus_state != FOCUS_NONE) {
        listen_audiomgr_release_channel(handle->m_audio_mgr, handle->m_id);
    }
}

static void _pcm_stream_handle_error(pcm_stream_player_t *handle, const char *reason, bool release_focus)
{
    if (handle == NULL) {
        return;
    }

    LISA_LOGE(TAG, "pcm stream error: id=%d, reason=%s", handle->m_id, reason ? reason : "unknown");
    pa_manager_refresh(PA_MGR_OFF, LS_PA_BASE_TIME, "pcm_stream_error");
    lisa_semaphore_give(handle->pause_sema);
    lisa_player_reset(handle->m_player);
    handle->m_stream_state = PCM_STREAM_STATE_ERROR;
    handle->m_is_preparing = false;
    handle->m_pause_preparing = false;
    handle->m_finish_requested = false;
    handle->m_manual_resume_required = false;
    handle->m_play_state = PLAYER_EVT_ERROR;
    _pcm_stream_notify_status(handle, PLAYER_EVT_ERROR);

    if (release_focus) {
        _pcm_stream_release_focus(handle);
    }
}

static void _pcm_stream_stop_inner(pcm_stream_player_t *handle, bool release_focus)
{
    if (handle == NULL || handle->m_player == NULL) {
        return;
    }

    pa_manager_refresh(PA_MGR_OFF, LS_PA_BASE_TIME, "pcm_stream_stop");

    if (handle->m_is_preparing) {
        lisa_player_pre_close(handle->m_player);
    }

    if (handle->m_stream_state != PCM_STREAM_STATE_IDLE &&
        handle->m_stream_state != PCM_STREAM_STATE_ERROR) {
        PlayerErr ret = lisa_player_stop_sync(handle->m_player);
        if (ret != PLAYER_OK) {
            LISA_LOGW(TAG, "pcm stream stop sync failed: %d", ret);
        }
    }

    lisa_player_reset(handle->m_player);
    _pcm_stream_reset_state(handle, PCM_STREAM_STATE_IDLE);

    if (release_focus) {
        _pcm_stream_release_focus(handle);
    }
}

static int _pcm_stream_player_callback(PlayerEvt evt, int arg1, int arg2, int id)
{
    pcm_stream_player_t *handle = s_pcm_stream_player;
    bool need_release_focus = false;

    (void)arg1;
    (void)arg2;

    if (handle == NULL || handle->m_id != id) {
        return 0;
    }

    handle->m_play_state = evt;
    LISA_LOGI(TAG, "player evt: id=%d, evt=%d, focus=%d, state=%d",
              id, evt, handle->m_focus_state, handle->m_stream_state);

    switch (evt) {
    case PLAYER_EVT_PREPARED:
        handle->m_is_preparing = false;
        if (handle->m_focus_state != FOREGROUND || handle->m_pause_preparing) {
            handle->m_stream_state = PCM_STREAM_STATE_PAUSED_BY_FOCUS;
            return 0;
        }

        pa_manager_refresh(PA_MGR_ON, LS_PA_FOREVER, "pcm_stream_play");
        if (lisa_player_play(handle->m_player) != PLAYER_OK) {
            _pcm_stream_handle_error(handle, "play after prepared failed", true);
        }
        return 0;

    case PLAYER_EVT_PLAYING:
        pa_manager_refresh(PA_MGR_ON, LS_PA_FOREVER, "pcm_stream_playing");
        handle->m_stream_state = handle->m_finish_requested ?
            PCM_STREAM_STATE_FINISHING : PCM_STREAM_STATE_PLAYING;
        _pcm_stream_notify_status(handle, evt);
        return 0;

    case PLAYER_EVT_PAUSED:
        pa_manager_refresh(PA_MGR_OFF, LS_PA_BASE_TIME, "pcm_stream_paused");
        handle->m_stream_state = PCM_STREAM_STATE_PAUSED_BY_FOCUS;
        lisa_semaphore_give(handle->pause_sema);
        _pcm_stream_notify_status(handle, evt);
        return 0;

    case PLAYER_EVT_STOPED:
        pa_manager_refresh(PA_MGR_OFF, LS_PA_BASE_TIME, "pcm_stream_stopped");
        lisa_semaphore_give(handle->pause_sema);
        _pcm_stream_reset_state(handle, PCM_STREAM_STATE_IDLE);
        _pcm_stream_notify_status(handle, evt);
        return 0;

    case PLAYER_EVT_PLAYBACK_COMPLETE:
        pa_manager_refresh(PA_MGR_OFF, LS_PA_BASE_TIME, "pcm_stream_complete");
        lisa_semaphore_give(handle->pause_sema);
        _pcm_stream_reset_state(handle, PCM_STREAM_STATE_IDLE);
        _pcm_stream_notify_status(handle, evt);
        need_release_focus = true;
        break;

    case PLAYER_EVT_ERROR:
        _pcm_stream_handle_error(handle, "lisa_player callback error", false);
        need_release_focus = true;
        break;

    default:
        _pcm_stream_notify_status(handle, evt);
        return 0;
    }

    if (need_release_focus) {
        _pcm_stream_release_focus(handle);
    }

    return 0;
}

static void _pcm_stream_on_focus_change(focus_state_e state, int by_which)
{
    pcm_stream_player_t *handle = s_pcm_stream_player;

    if (handle == NULL) {
        return;
    }

    handle->m_focus_state = state;
    LISA_LOGI(TAG, "focus change: id=%d, state=%s, by_which=%d, stream_state=%d",
              handle->m_id, listen_audiomgr_get_state_name(state), by_which, handle->m_stream_state);

    _pcm_stream_notify_focus(handle, state, by_which);

    if (state == BACKGROUND) {
        if (_pcm_stream_is_recognize_player(by_which)) {
            handle->m_manual_resume_required = true;
        }

        if (handle->m_stream_state == PCM_STREAM_STATE_PREPARING) {
            handle->m_pause_preparing = true;
            handle->m_stream_state = PCM_STREAM_STATE_PAUSED_BY_FOCUS;
            return;
        }

        if (handle->m_stream_state == PCM_STREAM_STATE_PLAYING ||
            handle->m_stream_state == PCM_STREAM_STATE_FINISHING) {
            handle->m_stream_state = PCM_STREAM_STATE_PAUSED_BY_FOCUS;
            pa_manager_refresh(PA_MGR_OFF, LS_PA_BASE_TIME, "pcm_stream_focus_bg");
            lisa_semaphore_reset(handle->pause_sema);
            if (lisa_player_pause(handle->m_player) != PLAYER_OK) {
                _pcm_stream_handle_error(handle, "pause on background failed", true);
            } else {
                lisa_semaphore_take(handle->pause_sema, PCM_STREAM_PAUSE_WAIT_TIMEOUT);
            }
        }
        return;
    }

    if (state == FOREGROUND) {
        if (_pcm_stream_is_recognize_player(by_which)) {
            handle->m_manual_resume_required = true;
            LISA_LOGI(TAG, "suppress auto resume on recognize foreground: by_which=%d", by_which);
            return;
        }

        if (handle->m_manual_resume_required) {
            LISA_LOGI(TAG, "clear manual resume gate on non-recognize foreground: by_which=%d", by_which);
            handle->m_manual_resume_required = false;
        }

        if (handle->m_pause_preparing) {
            handle->m_pause_preparing = false;
            if (handle->m_is_preparing) {
                handle->m_stream_state = PCM_STREAM_STATE_PREPARING;
                return;
            }

            pa_manager_refresh(PA_MGR_ON, LS_PA_FOREVER, "pcm_stream_play_prepared");
            if (lisa_player_play(handle->m_player) != PLAYER_OK) {
                _pcm_stream_handle_error(handle, "play prepared stream failed", true);
            } else {
                handle->m_stream_state = handle->m_finish_requested ?
                    PCM_STREAM_STATE_FINISHING : PCM_STREAM_STATE_PLAYING;
            }
            return;
        }

        if (handle->m_stream_state == PCM_STREAM_STATE_PAUSED_BY_FOCUS) {
            pa_manager_refresh(PA_MGR_ON, LS_PA_FOREVER, "pcm_stream_resume");
            if (lisa_player_resume_sync(handle->m_player) != PLAYER_OK) {
                _pcm_stream_handle_error(handle, "resume on foreground failed", true);
            } else {
                handle->m_stream_state = handle->m_finish_requested ?
                    PCM_STREAM_STATE_FINISHING : PCM_STREAM_STATE_PLAYING;
            }
        }
        return;
    }

    if (state == FOCUS_NONE && handle->m_stream_state != PCM_STREAM_STATE_IDLE &&
        handle->m_stream_state != PCM_STREAM_STATE_ERROR) {
        _pcm_stream_stop_inner(handle, false);
    }
}

pcm_stream_player_t *listen_pcm_stream_player_create(pcm_stream_player_config_t *config,
                                                     listen_audiomgr_t *audio_mgr)
{
    pcm_stream_player_t *handle;
    int ret;

    if (config == NULL || audio_mgr == NULL || s_pcm_stream_player != NULL) {
        return NULL;
    }

    handle = (pcm_stream_player_t *)lisa_mem_calloc(1, sizeof(pcm_stream_player_t));
    if (handle == NULL) {
        return NULL;
    }

    handle->m_id = config->id;
    handle->m_name = config->name;
    handle->m_audio_mgr = audio_mgr;
    handle->m_focus_state = FOCUS_NONE;
    handle->m_play_state = PLAYER_EVT_INIT;
    handle->m_stream_state = PCM_STREAM_STATE_IDLE;
    handle->m_player = lisa_player_create(config->name, config->id);
    handle->pause_sema = lisa_semaphore_create(2);

    if (handle->m_player == NULL || handle->pause_sema == NULL) {
        if (handle->m_player != NULL) {
            lisa_player_destory(handle->m_player);
        }
        lisa_mem_free(handle);
        return NULL;
    }

    ret = lisa_player_set_callback(handle->m_player, _pcm_stream_player_callback);
    if (ret != PLAYER_OK) {
        lisa_player_destory(handle->m_player);
        lisa_mem_free(handle);
        return NULL;
    }

    ret = listen_audiomgr_register_channel(audio_mgr,
                                           config->id,
                                           config->name,
                                           config->priority,
                                           config->capture_ids,
                                           config->capture_count,
                                           _pcm_stream_on_focus_change);
    if (ret != 0) {
        lisa_player_destory(handle->m_player);
        lisa_mem_free(handle);
        return NULL;
    }

    s_pcm_stream_player = handle;
    LISA_LOGI(TAG, "pcm stream player created: id=%d, name=%s", config->id, config->name);
    return handle;
}

void listen_pcm_stream_player_destroy(pcm_stream_player_t *handle)
{
    if (handle == NULL) {
        return;
    }

    listen_pcm_stream_player_stop(handle);
    if (handle->m_player != NULL) {
        lisa_player_destory(handle->m_player);
        handle->m_player = NULL;
    }

    if (s_pcm_stream_player == handle) {
        s_pcm_stream_player = NULL;
    }

    lisa_mem_free(handle);
}

int listen_pcm_stream_player_start(pcm_stream_player_t *handle, uint32_t sample_rate)
{
    char stream_url[96];
    PlayerErr ret;

    if (handle == NULL || handle->m_player == NULL || sample_rate == 0) {
        return -1;
    }

    if (handle->m_stream_state != PCM_STREAM_STATE_IDLE ||
        handle->m_focus_state != FOCUS_NONE) {
        listen_pcm_stream_player_stop(handle);
    }

    handle->m_sample_rate = sample_rate;
    handle->m_is_preparing = true;
    handle->m_pause_preparing = false;
    handle->m_finish_requested = false;
    handle->m_manual_resume_required = false;
    handle->m_stream_state = PCM_STREAM_STATE_PREPARING;
    handle->m_play_state = APP_PLAYER_PREPARING;

    lisa_player_reset(handle->m_player);
    _pcm_stream_notify_status(handle, APP_PLAYER_PREPARING);

    listen_audiomgr_acquire_channel(handle->m_audio_mgr, handle->m_id);

    snprintf(stream_url,
             sizeof(stream_url),
             "stream://type=pcm&rate=%u&channel=%u&bits=%u",
             sample_rate,
             PCM_STREAM_CHANNELS,
             PCM_STREAM_BITS);

    ret = lisa_player_seturl(handle->m_player, stream_url);
    if (ret != PLAYER_OK) {
        _pcm_stream_handle_error(handle, "set stream url failed", true);
        return -1;
    }

    return 0;
}

int listen_pcm_stream_player_write(pcm_stream_player_t *handle,
                                   const uint8_t *data,
                                   uint32_t size,
                                   uint32_t timeout_ms)
{
    if (handle == NULL || handle->m_player == NULL || data == NULL || size == 0) {
        return -1;
    }

    if (handle->m_stream_state == PCM_STREAM_STATE_IDLE ||
        handle->m_stream_state == PCM_STREAM_STATE_ERROR ||
        handle->m_stream_state == PCM_STREAM_STATE_FINISHING) {
        return -1;
    }

    if (handle->m_stream_state == PCM_STREAM_STATE_PAUSED_BY_FOCUS) {
        LISA_LOGW(TAG, "pcm stream write rejected while paused by focus");
        return -1;
    }

    return lisa_player_put_stream_data(handle->m_player, (uint8_t *)data, size, timeout_ms);
}

int listen_pcm_stream_player_finish(pcm_stream_player_t *handle)
{
    int ret;

    if (handle == NULL || handle->m_player == NULL) {
        return -1;
    }

    if (handle->m_stream_state == PCM_STREAM_STATE_IDLE ||
        handle->m_stream_state == PCM_STREAM_STATE_ERROR) {
        return -1;
    }

    if (handle->m_finish_requested) {
        return 0;
    }

    handle->m_finish_requested = true;
    if (handle->m_stream_state == PCM_STREAM_STATE_PLAYING) {
        handle->m_stream_state = PCM_STREAM_STATE_FINISHING;
    }

    ret = lisa_player_put_stream_data(handle->m_player, NULL, 0, 0);
    if (ret < 0) {
        handle->m_finish_requested = false;
        return ret;
    }

    return 0;
}

void listen_pcm_stream_player_stop(pcm_stream_player_t *handle)
{
    _pcm_stream_stop_inner(handle, true);
}

void listen_pcm_stream_player_pause(pcm_stream_player_t *handle)
{
    if (handle == NULL || handle->m_player == NULL) {
        return;
    }

    if (handle->m_stream_state == PCM_STREAM_STATE_PREPARING) {
        handle->m_pause_preparing = true;
        handle->m_stream_state = PCM_STREAM_STATE_PAUSED_BY_FOCUS;
        return;
    }

    if (handle->m_stream_state == PCM_STREAM_STATE_PLAYING ||
        handle->m_stream_state == PCM_STREAM_STATE_FINISHING) {
        handle->m_stream_state = PCM_STREAM_STATE_PAUSED_BY_FOCUS;
        pa_manager_refresh(PA_MGR_OFF, LS_PA_BASE_TIME, "pcm_stream_pause");
        lisa_semaphore_reset(handle->pause_sema);
        if (lisa_player_pause(handle->m_player) != PLAYER_OK) {
            _pcm_stream_handle_error(handle, "manual pause failed", true);
        } else {
            lisa_semaphore_take(handle->pause_sema, PCM_STREAM_PAUSE_WAIT_TIMEOUT);
        }
    }
}

void listen_pcm_stream_player_resume(pcm_stream_player_t *handle)
{
    if (handle == NULL || handle->m_player == NULL) {
        return;
    }

    if (handle->m_focus_state != FOREGROUND) {
        return;
    }

    handle->m_manual_resume_required = false;

    if (handle->m_pause_preparing) {
        handle->m_pause_preparing = false;
        if (handle->m_is_preparing) {
            handle->m_stream_state = PCM_STREAM_STATE_PREPARING;
            return;
        }

        pa_manager_refresh(PA_MGR_ON, LS_PA_FOREVER, "pcm_stream_resume_play");
        if (lisa_player_play(handle->m_player) != PLAYER_OK) {
            _pcm_stream_handle_error(handle, "resume prepared stream failed", true);
        } else {
            handle->m_stream_state = handle->m_finish_requested ?
                PCM_STREAM_STATE_FINISHING : PCM_STREAM_STATE_PLAYING;
        }
        return;
    }

    if (handle->m_stream_state == PCM_STREAM_STATE_PAUSED_BY_FOCUS) {
        pa_manager_refresh(PA_MGR_ON, LS_PA_FOREVER, "pcm_stream_resume_sync");
        if (lisa_player_resume_sync(handle->m_player) != PLAYER_OK) {
            _pcm_stream_handle_error(handle, "manual resume failed", true);
        } else {
            handle->m_stream_state = handle->m_finish_requested ?
                PCM_STREAM_STATE_FINISHING : PCM_STREAM_STATE_PLAYING;
        }
    }
}

void listen_pcm_stream_player_add_callback(pcm_stream_player_t *handle,
                                           pcm_stream_player_callback_t *callback)
{
    if (handle != NULL) {
        handle->m_callback = callback;
    }
}
