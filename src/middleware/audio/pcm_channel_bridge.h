#ifndef __PCM_CHANNEL_BRIDGE_H__
#define __PCM_CHANNEL_BRIDGE_H__

#include <stdint.h>
#include "pcm_input_channel.h"

typedef enum {
    PCM_CHANNEL_BRIDGE_STEREO_LEFT = 0,
    PCM_CHANNEL_BRIDGE_STEREO_RIGHT,
    PCM_CHANNEL_BRIDGE_STEREO_MIX,
} pcm_channel_bridge_stereo_policy_e;

typedef enum {
    PCM_CHANNEL_BRIDGE_EVENT_PREEMPTED = 0,
    PCM_CHANNEL_BRIDGE_EVENT_RESUMED,
    PCM_CHANNEL_BRIDGE_EVENT_STOPPED,
    PCM_CHANNEL_BRIDGE_EVENT_ERROR,
} pcm_channel_bridge_event_e;

typedef void (*pcm_channel_bridge_event_cb_t)(pcm_channel_bridge_event_e event, int reason, void *arg);

typedef struct {
    pcm_input_channel_t *channel;
    pcm_channel_bridge_stereo_policy_e stereo_policy;
    uint32_t read_timeout_ms;
} pcm_channel_bridge_start_config_t;

typedef struct pcm_channel_bridge_s pcm_channel_bridge_t;

pcm_channel_bridge_t *pcm_channel_bridge_create(int player_id);
void pcm_channel_bridge_destroy(pcm_channel_bridge_t *bridge);
int pcm_channel_bridge_start(pcm_channel_bridge_t *bridge,
                             const pcm_channel_bridge_start_config_t *config,
                             pcm_channel_bridge_event_cb_t cb,
                             void *arg);
int pcm_channel_bridge_stop(pcm_channel_bridge_t *bridge);
int pcm_channel_bridge_pause(pcm_channel_bridge_t *bridge);
int pcm_channel_bridge_resume(pcm_channel_bridge_t *bridge);

#endif
