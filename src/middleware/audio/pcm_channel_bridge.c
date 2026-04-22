#define TAG "pcm_channel_bridge"

#include "pcm_channel_bridge.h"
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include "lisa_device.h"
#include "lisa_log.h"
#include "lisa_mem.h"
#include "lisa_semaphore.h"
#include "lisa_thread.h"
#include "lisa_typedef.h"
#include "player_mgr.h"

#define PCM_CHANNEL_BRIDGE_READ_TIMEOUT_MS (100)
#define PCM_CHANNEL_BRIDGE_STACK_SIZE      (4 * 1024)

struct pcm_channel_bridge_s {
    int player_id;
    pcm_input_channel_t *channel;
    pcm_input_format_t format;
    pcm_channel_bridge_stereo_policy_e stereo_policy;
    pcm_channel_bridge_event_cb_t event_cb;
    void *event_arg;
    lisa_thread_t *worker;
    lisa_semaphore_t *worker_done;
    uint8_t *scratch;
    uint32_t scratch_size;
    uint32_t read_timeout_ms;
    focus_state_e focus_state;
    volatile bool active;
    volatile bool stop_requested;
    volatile bool paused_by_focus;
    volatile bool preempted;
    volatile bool manual_pause;
    volatile bool manual_resume_required;
    volatile bool stopped_event_sent;
    int preempted_by;
    int stop_reason;
};

static pcm_channel_bridge_t *s_pcm_channel_bridge = NULL;

static bool _pcm_channel_bridge_is_recognize_player(int player_id)
{
    player_config_t *config;

    if (player_id < 0) {
        return false;
    }

    config = player_mgr_get_config(player_id);
    return config != NULL && config->fg_action == PLAY_ACTION_RECOGNIZE;
}

static void _pcm_channel_bridge_emit(pcm_channel_bridge_t *bridge,
                                     pcm_channel_bridge_event_e event,
                                     int reason)
{
    if (bridge != NULL && bridge->event_cb != NULL) {
        bridge->event_cb(event, reason, bridge->event_arg);
    }
}

static int _pcm_channel_bridge_prepare_scratch(pcm_channel_bridge_t *bridge, uint32_t size)
{
    if (bridge->scratch_size >= size) {
        return 0;
    }

    if (bridge->scratch != NULL) {
        lisa_mem_free(bridge->scratch);
    }

    bridge->scratch = (uint8_t *)lisa_mem_alloc(size);
    if (bridge->scratch == NULL) {
        bridge->scratch_size = 0;
        return -1;
    }

    bridge->scratch_size = size;
    return 0;
}

static int _pcm_channel_bridge_convert_frame(pcm_channel_bridge_t *bridge,
                                             const pcm_input_frame_t *frame,
                                             const uint8_t **out_data,
                                             uint32_t *out_size)
{
    const int16_t *src;
    int16_t *dst;
    uint32_t samples;

    if (bridge == NULL || frame == NULL || out_data == NULL || out_size == NULL) {
        return -1;
    }

    if (bridge->format.bits_per_sample != 16) {
        return -1;
    }

    if (bridge->format.channels == 1) {
        *out_data = frame->data;
        *out_size = frame->size;
        return 0;
    }

    if (bridge->format.channels != 2 || (frame->size % 4U) != 0U) {
        return -1;
    }

    samples = frame->size / 4U;
    if (_pcm_channel_bridge_prepare_scratch(bridge, samples * sizeof(int16_t)) != 0) {
        return -1;
    }

    src = (const int16_t *)frame->data;
    dst = (int16_t *)bridge->scratch;
    for (uint32_t i = 0; i < samples; ++i) {
        int16_t left = src[i * 2U];
        int16_t right = src[i * 2U + 1U];

        if (bridge->stereo_policy == PCM_CHANNEL_BRIDGE_STEREO_RIGHT) {
            dst[i] = right;
        } else if (bridge->stereo_policy == PCM_CHANNEL_BRIDGE_STEREO_MIX) {
            dst[i] = (int16_t)(((int32_t)left + (int32_t)right) / 2);
        } else {
            dst[i] = left;
        }
    }

    *out_data = bridge->scratch;
    *out_size = samples * sizeof(int16_t);
    return 0;
}

static void _pcm_channel_bridge_worker(void *arg)
{
    pcm_channel_bridge_t *bridge = (pcm_channel_bridge_t *)arg;

    while (bridge != NULL && bridge->stop_requested == false) {
        pcm_input_frame_t frame = {0};
        const uint8_t *play_data = NULL;
        uint32_t play_size = 0;
        int ret;

        ret = pcm_input_channel_read_frame(bridge->channel,
                                           &frame,
                                           bridge->read_timeout_ms);
        if (ret == LISA_DEVICE_ERR_TIMEOUT) {
            continue;
        }

        if (ret == LISA_DEVICE_ERR_NOT_READY) {
            (void)player_mgr_stream_finish(bridge->player_id);
            if (bridge->stopped_event_sent == false) {
                bridge->stopped_event_sent = true;
                bridge->stop_reason = 0;
                _pcm_channel_bridge_emit(bridge, PCM_CHANNEL_BRIDGE_EVENT_STOPPED, 0);
            }
            break;
        }

        if (bridge->stop_requested) {
            break;
        }

        if (ret != LISA_DEVICE_OK) {
            LISA_LOGE(TAG, "read frame failed: %d", ret);
            _pcm_channel_bridge_emit(bridge, PCM_CHANNEL_BRIDGE_EVENT_ERROR, ret);
            break;
        }

        if (bridge->paused_by_focus) {
            continue;
        }

        if (_pcm_channel_bridge_convert_frame(bridge, &frame, &play_data, &play_size) != 0) {
            LISA_LOGE(TAG, "convert frame failed");
            _pcm_channel_bridge_emit(bridge, PCM_CHANNEL_BRIDGE_EVENT_ERROR, -1);
            break;
        }

        while (play_size > 0U && bridge->stop_requested == false) {
            ret = player_mgr_stream_write(bridge->player_id,
                                          play_data,
                                          play_size,
                                          bridge->read_timeout_ms);
            if (ret < 0) {
                if (bridge->paused_by_focus) {
                    break;
                }

                LISA_LOGE(TAG, "stream write failed: %d", ret);
                _pcm_channel_bridge_emit(bridge, PCM_CHANNEL_BRIDGE_EVENT_ERROR, ret);
                bridge->stop_requested = true;
                break;
            }

            if (ret == 0) {
                lisa_thread_delay(1);
                continue;
            }

            play_data += (uint32_t)ret;
            play_size -= (uint32_t)ret;
        }
    }

    bridge->worker = NULL;
    bridge->active = false;
    lisa_semaphore_give(bridge->worker_done);
}

static void _pcm_channel_bridge_focus_cb(int player_id, focus_state_e state, int by_which, void *arg)
{
    pcm_channel_bridge_t *bridge = s_pcm_channel_bridge;

    (void)arg;

    if (bridge == NULL || bridge->player_id != player_id || bridge->active == false) {
        return;
    }

    bridge->focus_state = state;

    if (state == BACKGROUND) {
        if (_pcm_channel_bridge_is_recognize_player(by_which)) {
            bridge->manual_resume_required = true;
        }

        bridge->paused_by_focus = true;
        if (bridge->preempted == false) {
            bridge->preempted = true;
            bridge->preempted_by = by_which;
            (void)pcm_input_channel_pause(bridge->channel);
            _pcm_channel_bridge_emit(bridge, PCM_CHANNEL_BRIDGE_EVENT_PREEMPTED, by_which);
        }
        return;
    }

    if (state == FOREGROUND) {
        if (_pcm_channel_bridge_is_recognize_player(by_which)) {
            bridge->manual_resume_required = true;
            LISA_LOGI(TAG, "suppress source resume on recognize foreground: by_which=%d", by_which);
            return;
        }

        if (bridge->manual_pause) {
            return;
        }

        if (bridge->manual_resume_required) {
            LISA_LOGI(TAG, "clear source resume gate on non-recognize foreground: by_which=%d", by_which);
            bridge->manual_resume_required = false;
        }

        bridge->paused_by_focus = false;
        (void)pcm_input_channel_resume(bridge->channel);
        if (bridge->preempted) {
            bridge->preempted = false;
            _pcm_channel_bridge_emit(bridge, PCM_CHANNEL_BRIDGE_EVENT_RESUMED, bridge->preempted_by);
        }
        return;
    }

    if (state == FOCUS_NONE) {
        bridge->paused_by_focus = true;
        bridge->stop_requested = true;
        bridge->manual_pause = false;
        bridge->manual_resume_required = false;
        if (bridge->channel != NULL) {
            (void)pcm_input_channel_stop(bridge->channel);
        }
        if (by_which != player_id && bridge->stopped_event_sent == false) {
            bridge->stopped_event_sent = true;
            bridge->stop_reason = by_which;
            _pcm_channel_bridge_emit(bridge, PCM_CHANNEL_BRIDGE_EVENT_STOPPED, by_which);
        }
    }
}

pcm_channel_bridge_t *pcm_channel_bridge_create(int player_id)
{
    pcm_channel_bridge_t *bridge;

    if (s_pcm_channel_bridge != NULL) {
        return NULL;
    }

    bridge = (pcm_channel_bridge_t *)lisa_mem_calloc(1, sizeof(*bridge));
    if (bridge == NULL) {
        return NULL;
    }

    bridge->player_id = player_id;
    bridge->worker_done = lisa_semaphore_create(1);
    if (bridge->worker_done == NULL) {
        lisa_mem_free(bridge);
        return NULL;
    }

    if (player_mgr_register_focus_cb(player_id, _pcm_channel_bridge_focus_cb, NULL) != 0) {
        lisa_semaphore_delete(bridge->worker_done);
        lisa_mem_free(bridge);
        return NULL;
    }

    s_pcm_channel_bridge = bridge;
    return bridge;
}

void pcm_channel_bridge_destroy(pcm_channel_bridge_t *bridge)
{
    if (bridge == NULL) {
        return;
    }

    (void)pcm_channel_bridge_stop(bridge);
    if (bridge->scratch != NULL) {
        lisa_mem_free(bridge->scratch);
    }
    if (bridge->worker_done != NULL) {
        lisa_semaphore_delete(bridge->worker_done);
    }
    if (s_pcm_channel_bridge == bridge) {
        s_pcm_channel_bridge = NULL;
    }
    lisa_mem_free(bridge);
}

int pcm_channel_bridge_start(pcm_channel_bridge_t *bridge,
                             const pcm_channel_bridge_start_config_t *config,
                             pcm_channel_bridge_event_cb_t cb,
                             void *arg)
{
    lisa_thread_attr_t attr = {
        .name = (uint8_t *)"pcm_bridge",
        .stack_size = PCM_CHANNEL_BRIDGE_STACK_SIZE,
        .priority = LISA_OS_PRIORITY_ABOVE_NORMAL,
    };
    int ret;

    if (bridge == NULL || config == NULL || config->channel == NULL) {
        return -1;
    }

    if (bridge->active) {
        return -1;
    }

    bridge->channel = config->channel;
    bridge->stereo_policy = config->stereo_policy;
    bridge->event_cb = cb;
    bridge->event_arg = arg;
    bridge->read_timeout_ms = (config->read_timeout_ms == 0) ?
        PCM_CHANNEL_BRIDGE_READ_TIMEOUT_MS : config->read_timeout_ms;
    bridge->stop_requested = false;
    bridge->paused_by_focus = false;
    bridge->preempted = false;
    bridge->manual_pause = false;
    bridge->manual_resume_required = false;
    bridge->stopped_event_sent = false;
    bridge->focus_state = FOCUS_NONE;
    bridge->preempted_by = bridge->player_id;
    bridge->stop_reason = 0;
    bridge->active = true;
    lisa_semaphore_clear(bridge->worker_done);

    ret = pcm_input_channel_open(bridge->channel);
    if (ret != LISA_DEVICE_OK) {
        goto start_fail;
    }

    ret = pcm_input_channel_get_format(bridge->channel, &bridge->format);
    if (ret != LISA_DEVICE_OK) {
        goto start_fail_close;
    }

    if (bridge->format.bits_per_sample != 16 ||
        (bridge->format.channels != 1 && bridge->format.channels != 2)) {
        ret = -1;
        goto start_fail_close;
    }

    ret = player_mgr_stream_start(bridge->player_id, bridge->format.sample_rate);
    if (ret != 0) {
        goto start_fail_close;
    }

    if (bridge->stop_requested) {
        ret = -1;
        goto start_fail_player;
    }

    ret = pcm_input_channel_start(bridge->channel);
    if (ret != LISA_DEVICE_OK) {
        goto start_fail_player;
    }

    if (bridge->stop_requested) {
        ret = -1;
        goto start_fail_channel;
    }

    bridge->worker = lisa_thread_create(&attr, _pcm_channel_bridge_worker, bridge);
    if (bridge->worker == NULL) {
        ret = -1;
        goto start_fail_channel;
    }

    return 0;

start_fail_channel:
    (void)pcm_input_channel_stop(bridge->channel);

start_fail_player:
    player_mgr_stop(bridge->player_id);

start_fail_close:
    pcm_input_channel_close(bridge->channel);

start_fail:
    bridge->worker = NULL;
    bridge->active = false;
    bridge->channel = NULL;
    bridge->stop_requested = false;
    bridge->paused_by_focus = false;
    bridge->preempted = false;
    bridge->manual_pause = false;
    bridge->manual_resume_required = false;
    bridge->stopped_event_sent = false;
    bridge->focus_state = FOCUS_NONE;
    bridge->preempted_by = bridge->player_id;
    bridge->stop_reason = 0;
    return ret;
}

int pcm_channel_bridge_stop(pcm_channel_bridge_t *bridge)
{
    bool stopped_event_sent;
    int stop_reason;

    if (bridge == NULL) {
        return -1;
    }

    if (bridge->active == false && bridge->channel == NULL) {
        return 0;
    }

    bridge->stop_requested = true;
    if (bridge->channel != NULL) {
        (void)pcm_input_channel_stop(bridge->channel);
    }

    if (bridge->active) {
        (void)lisa_semaphore_take(bridge->worker_done, bridge->read_timeout_ms + 200U);
    }

    if (bridge->channel != NULL) {
        pcm_input_channel_close(bridge->channel);
    }
    player_mgr_stop(bridge->player_id);

    stopped_event_sent = bridge->stopped_event_sent;
    stop_reason = bridge->stop_reason;
    bridge->worker = NULL;
    bridge->channel = NULL;
    bridge->active = false;
    bridge->stop_requested = false;
    bridge->paused_by_focus = false;
    bridge->preempted = false;
    bridge->manual_pause = false;
    bridge->manual_resume_required = false;
    bridge->stopped_event_sent = false;
    bridge->focus_state = FOCUS_NONE;
    bridge->preempted_by = bridge->player_id;
    bridge->stop_reason = 0;
    if (stopped_event_sent == false) {
        _pcm_channel_bridge_emit(bridge, PCM_CHANNEL_BRIDGE_EVENT_STOPPED, stop_reason);
    }
    return 0;
}

int pcm_channel_bridge_pause(pcm_channel_bridge_t *bridge)
{
    if (bridge == NULL || bridge->active == false || bridge->channel == NULL) {
        return -1;
    }

    bridge->manual_pause = true;
    bridge->paused_by_focus = true;
    return pcm_input_channel_pause(bridge->channel);
}

int pcm_channel_bridge_resume(pcm_channel_bridge_t *bridge)
{
    int ret;

    if (bridge == NULL || bridge->active == false || bridge->channel == NULL) {
        return -1;
    }

    bridge->manual_pause = false;
    bridge->manual_resume_required = false;

    if (bridge->focus_state != FOREGROUND) {
        return 0;
    }

    bridge->paused_by_focus = false;
    ret = pcm_input_channel_resume(bridge->channel);
    if (ret != 0) {
        bridge->paused_by_focus = true;
        return ret;
    }

    if (bridge->preempted) {
        bridge->preempted = false;
        _pcm_channel_bridge_emit(bridge, PCM_CHANNEL_BRIDGE_EVENT_RESUMED, bridge->preempted_by);
    }

    return 0;
}
