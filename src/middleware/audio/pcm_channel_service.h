#ifndef __PCM_CHANNEL_SERVICE_H__
#define __PCM_CHANNEL_SERVICE_H__

#include "pcm_flash_channel.h"
#include "pcm_input_channel.h"
#include "pcm_channel_bridge.h"

int pcm_channel_service_get_default_flash_config(pcm_flash_channel_config_t *config);
int pcm_channel_service_init(void);
int pcm_channel_service_start_channel(pcm_input_channel_t *channel,
                                      pcm_channel_bridge_stereo_policy_e stereo_policy,
                                      uint32_t read_timeout_ms,
                                      pcm_channel_bridge_event_cb_t cb,
                                      void *arg);
int pcm_channel_service_start_default_flash(pcm_channel_bridge_event_cb_t cb, void *arg);
int pcm_channel_service_start_flash(const pcm_flash_channel_config_t *config,
                                    pcm_channel_bridge_event_cb_t cb,
                                    void *arg);
int pcm_channel_service_stop(void);
int pcm_channel_service_pause(void);
int pcm_channel_service_resume(void);

#endif
